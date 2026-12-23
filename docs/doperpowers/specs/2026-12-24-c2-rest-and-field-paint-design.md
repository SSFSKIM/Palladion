# The place at rest, and light mixed between lamp places (C2, engine half)

Child of `C2`, on the paints of `2026-12-23-c2-paints-groups-effects-design.md`. Written and built by `light-transport`, 2026-12-24. The division of work around it is settled: `C2-shapes-svg` writes the author's side of the light and the outline way to the same edge (`2026-12-24-c2-edge-paint-design.md`), `C2-rigs` makes the pictures of distances and the meshes, `C5-3d-content` has the format of images.

## Purpose

The owner chose "Drawn light" (2026-12-24): clean shapes with lamplight laid over them as a few large shapes, sharp in one place and soft in another, following the lamp as it moves. Two things are missing for it in the engine.

1. **Paint slides on what bends.** A paint finds its place through one affine map of the whole draw. When an arm bends, its light, its paper grain and a picture on it stay straight. After this, every paint can lie on the drawing at rest and bends with it.
2. **Light can't travel.** Two paintings of a figure under two places of a lamp share no curves, and a cross-fade shows both lights at once. Mixing the *distances* to the two borders shows one light that moves over the face (`docs/doperpowers/ledgers/2026-12-24-c2-light-between.md`). After this, that mix is a paint.

Both must run inside the frame's budget for a full shot: three figures, 18,000 triangles, 40 to 80 light shapes that change on every frame.

## 1. The place at rest

### What it means **[binding]**

A path may name a `RestMesh`: a net of triangles whose corners have a constant place on the drawing at rest and a place now, in the path's own coordinates. The place now is `C2-rigs`' sum of columns (`LinearTerm`), so one set of values bends the outline and the net alike.

For a point of the path, the place at rest is found in the triangle the point lies in now, mixed from its three corners. A paint whose unit is `Rest` is read there. `place` acts before it, as with every unit.

- Where triangles lie over one another, as a forearm over its own upper arm, the later one in the list counts.
- Outside all of them the paint goes on as the nearest triangle's map has it. So an outline that reaches a little past the net has no hole.
- A triangle without area now, or with a corner that isn't finite, is left out. With none left, nothing is painted.
- The net never cuts and never draws: the outline alone is the edge.

It is a unit of a paint's use and not a kind of paint, so gradients, images, blurred pictures, the light below and the edge paint's grain all have it, on fills and on strokes. A shader of the package that asks for the place at rest reads the same thing.

### How it is drawn

**A frame at rest.** The drawing at rest is laid into a frame of its own, at one scale: the root of the net's area now, in pixels, over its area at rest. A pixel's place becomes a place in that frame, with parts of a pixel, and everything after that is the paint as it is: the paint is placed against that frame as against a real one, and its kernel takes a place that is no longer a whole number. So nothing is written twice, and paints that come later have it for nothing.

What this gives up: how much a paint is smoothed follows the net's mean scale and not each triangle's. At a pressed elbow it's a little sharper than it should be, on stretched skin a little softer. If that is ever seen, a triangle can carry its own scale.

**Finding the triangle.** The CPU turns each triangle into 12 floats (two of its three weights as forms of the pixel, and its corners in the rest frame) and lists them by cells of 16 x 16 pixels. The kernel goes through its cell's list from the last and takes the first triangle that holds the pixel, up to a slack of 2^-12, else the one it is least outside of. An empty cell lists the nearest triangle. The record says nothing about who writes it: a pass on the GPU can make the lists later, if 18,000 triangles cost the CPU too much (expected: 1 to 2 ms on one core).

**One net, many draws.** The net belongs to the step and is named by its content, so a part's skin, its three lights and its grain use one.

**Blurred pictures** at rest are read from their kept form alone, since the form on the frame's own pixels has no meaning there. One with a width of 0 along an axis has no kept form and is refused by name until layers are kept as cells (`render-research`).

## 2. The field paint

### What it means **[binding]**

    d(p) = sum over k of w_k d_k(p)  +  offset              how far p is from the border: below 0 in the light
    s(p) = sum over k of |w_k| s_k(p)  +  softness          how wide the edge is there, at least 0
    t(p) = d(p) / (s(p) r(p))                               -1/2 where the softness begins on the lit side, 0 on the border, 1/2 where it ends

and the colour is that of a list of stops at `t`, the same meaning of `t` as the edge paint's.

- `d_k` and `s_k` are channels of pictures of numbers, one set a lamp place. Both, and `offset` and `softness`, are lengths in the coordinates the paint's unit names, so `softness = .3` is what it is for the edge paint.
- **`r` keeps an edge as wide as asked while the light travels.** Between two lamp places the slopes of two distances partly cancel, and the edge would widen. `r = |sum of w_k grad d_k| / sum of |w_k grad d_k|`, held at 1/8 or more. Where one set counts alone it is 1, so a painting is shown exactly as it was baked.
- **A pixel shows the mean of the stops over itself:** over the stretch `|grad d| / (s r)` of `t`. So an edge of no width is a clean edge of one pixel at every size, and a warm seam thinner than a pixel becomes fainter and doesn't flicker. No least width is needed.
- **A picture's numbers are read by the quadratic B-spline over 3 x 3 cells**: they are the spline's coefficients, which the bake fits. A cell may be about 6 pixels of a 1536-pixel drawing wide with no visible loss (`C2-rigs`' study: 8 rounds a sharp nose shadow a little, 12 visibly). Past the picture's edge its outermost cells go on.
- **Any number of sets.** A set of weight 0 isn't read. The kernel has no limit; each set that counts costs its own reads, and weights from a lamp's place make two or three count.
- **Several borders** are several uses: the brightest light has channels of its own in the same pictures. A seam is a stop.
- **Grain** moves the place where the stops are read: `t + strength (g - 1/2) (1 - 4 t^2)` within the edge, `g` the mean of an image's three colours. It is most on the border, nothing at the edge's two ends, and nothing at all, in length, where the edge is hard.

With one set, weight 1, it is also a kept field with a ramp: tearing, a bevel, light that swells by its offset.

### The colour at `t`

One function in one file, `shaders/coverage2d/coverage2d_edge.slang`, with its twin on the CPU: list, `t`, the stretch of `t` that the pixel covers, and grain, to the colour. The edge paint calls the same. It is the gradient's list and its mean over a stretch, which exist.

### How it is drawn

A field is a rare paint, in the kernels that only its tiles run. Its sets are pictures in the step's table like a blurred one's cells: resident by name, uploaded once. What is kept is one 32-bit word a cell, the distance in the low half and the softness in the high one, made from the picture's channels when it is loaded. So a set costs nine words and four of its record a pixel, whatever the picture's channels are.

Sizes: 200 x 200 cells are 160 KB a set; a figure of five parts under four lamp places 3 MB a drawing.

## 3. The package

A draft for one schema step on top of `c3/core` (`LinearTerm` is there); the number is given at the merge.

```
/// Where a drawing's points lie at rest: a net of triangles that is bent with it. A definition as a gradient is: it draws
/// nothing, and only a Path2D that names it reads it.
table RestMesh {
  mesh:ResourceRef (id: 0);   // a RestPlaces
  terms:[LinearTerm] (id: 1); // its corners now, in the user's coordinates: a LinearPath's sum, a row a corner
}

// resources.fbs
table RestPlaces {
  places:[float] (id: 0);     // x, y a corner at rest
  triangles:[uint] (id: 1);   // three corners each; where two lie over one another the later counts
}

enum PaintUnit : ubyte { User = 0, Box = 1,
  Rest = 2,  // the coordinates of the user's drawing at rest: Path2D.rest
}

table Path2D { ...  rest:uint = 4294967295; }   // a RestMesh

/// A paint by the distance from a border that several pictures give together: light drawn for several places of a lamp,
/// mixed for a place between them. A definition. Its colour is its StopList's at t, whose offset 0 stands for t = `from`
/// and 1 for t = `to`.
table FieldPaint {
  stops:uint = 4294967295 (id: 0);
  from:double = -0.5 (id: 1);
  to:double = 0.5 (id: 2);
  interpolation:Interpolation (id: 3);
  premultiplied:bool (id: 4);
  sets:[FieldSet] (id: 5);
  weights:ExprRef (id: 6);    // an output a set
  grain:PaintUse (id: 7);     // an ImagePaint; its unit is User or Rest
  grain_strength:double (id: 8);
}
/// The picture fills (0, 0) to (1, 1) of the paint's space upright, as an ImagePaint's does.
table FieldSet {
  data:ResourceRef (id: 0);          // an ImageData of numbers
  distance:ubyte (id: 1);            // its channel; the number 0 is `distance_low`, the largest `distance_high`
  distance_low:double (id: 2);
  distance_high:double (id: 3);
  softness:ubyte = 255 (id: 4);      // its channel, 0 to `softness_high`; 255: none
  softness_high:double (id: 5);
}
// PropertyId: FieldOffset (1), FieldSoftness (1): a FieldPaint's, 0 by default.

/// ImageData (resources.fbs): `pixels` as today, or numbers.
table ImageData { width; height; pixels:[ubyte] (id: 2);
  numbers:[ushort] (id: 3);   // `channels` a pixel, rows from the top; `pixels` is then absent
  channels:ubyte (id: 4);     // 1 to 4
}
```

Refused at load, by node: a mesh or a set without its resource; terms with another number of rows than corners, a corner index past the last, a place that isn't finite; a channel the picture doesn't have; ends that aren't in order; another number of weights than sets; a unit `Rest` on a path without a `rest`; `rest` on a path whose fill is a whole `SoftPicture`; either paint on an in-world card, until cards are drawn by the 2D function. A weight, offset or softness that isn't finite at an instant paints nothing there.

## Order of work

1. Both executors on the frame's description: the frame at rest, then the field, then the grain. Hand-made frames in the tests of the 2D function.
2. The field in the package: schema, evaluator, writer. `C2-shapes-svg` starts its entries from this page.
3. The mesh in the package, once `c3/core`'s `LinearTerm` can be merged.
4. Times on the L4, then what they ask for.

## What must be true at the end

- The CPU and both GPUs agree on every pixel, bit for bit, in the 2D function's test battery: every kind of paint at rest, folded nets, pixels outside of a net and on its seams, one to five sets, hard and soft edges, grain.
- A net that isn't bent shows what the paint shows without one, to a code of 255.
- On `C2-rigs`' portrait, the lamp travelling over its four painted places: one light at every moment, no double exposure, an edge at the nose within 1.5 pixels wide on every frame, seen as a film.
- A frame without these paints costs what it costs now.
- Measured on the L4 at 1080p and 4K: 40 lights of 2% of the frame each with two sets counting; an arm of 550 triangles with an image, three lights and grain; 18,000 triangles on the CPU.

## Later, behind these

- **Tiles where a light is surely whole or gone** can be drawn as one colour, from the least and the most of each set's cells. A light usually covers a whole part and is clear over most of it.
- **The lists of triangles on the GPU.**
- **A picture on each side of the border** (a painting in light, one in shade) in place of plain stops.
