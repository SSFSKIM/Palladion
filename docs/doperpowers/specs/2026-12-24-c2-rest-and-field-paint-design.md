# The place at rest, and light mixed between lamp places (C2, engine half)

Child of `C2`, on the paints of `2026-12-23-c2-paints-groups-effects-design.md`. Written and built by `light-transport`, 2026-12-24. The division of work around it is settled: `C2-shapes-svg` writes the author's side of the light and the outline way to the same edge (`2026-12-24-c2-edge-paint-design.md`), `C2-rigs` makes the pictures of distances and the meshes, `C5-3d-content` has the format of images. Read by all of them and `palladion-architecture-design`, and by an independent reviewer, the same day; their changes are in.

## Purpose

The owner chose "Drawn light" (2026-12-24): clean shapes with lamplight laid over them as a few large shapes, sharp in one place and soft in another, following the lamp as it moves. Two things are missing for it in the engine.

1. **Paint slides on what bends.** A paint finds its place through one affine map of the whole draw. When an arm bends, its light, its paper grain and a picture on it stay straight. After this, every paint can lie on the drawing at rest and bends with it.
2. **Light can't travel.** Two paintings of a figure under two places of a lamp share no curves, and a cross-fade shows both lights at once. Mixing the *distances* to the two borders shows one light that moves over the face (`docs/doperpowers/ledgers/2026-12-24-c2-light-between.md`). After this, that mix is a paint.

Both must run inside the frame's budget for a full shot: three figures, 18,000 triangles, 40 to 80 light shapes that change on every frame.

## 1. The place at rest

### What it means **[binding]**

A path may name a `RestMesh`: a net of triangles whose corners have a constant place on the drawing at rest and a place now, in the path's own coordinates. The place now is `C2-rigs`' sum of columns (`LinearTerm`), so one set of values bends the outline and the net alike.

For a point of the path, the place at rest is found in the triangle the point lies in now, mixed from its three corners. A paint whose unit is `Rest` is read there. `place` acts before it, as with every unit.

- Where triangles lie over one another, as a forearm over its own upper arm, the later one in the list counts. The one below doesn't show through where the paint above is clear, so a limb that crosses its own body *with a picture of its own* is a layer of its own.
- **A pixel may lie at several places at rest, and has the mean over them** (`rest.cpp`, `coverage2d_rest.slang`; the same bits). Where two parts lie over one another in it, each has as much as the pixel's 64 samples see of it, read in the middle of that; what has folded over, the other side of a cloth, counts only where nothing else shows, since an outline ends there. Where the drawing is squeezed to less than 1/1.5 of the whole's size, before it folds and beside a fold, its paint is read at as many places side by side as it gains by the pixel, 8 at most and 4 across those. A form's lights and a soft edge are found once for each part, at its middle: a form reads its brush marks as their mean over the pixel by itself. On a plane each part is read at one place, since every reader there takes in all that a pixel covers, and the two are mixed as light. A net's cells say where either can be (`NET_LAPS`, `NET_SQUEEZES`), and from them the net carries a map of the output's tiles that have such a pixel (`CREASES_*`; a plane has one of its own). Those tiles have a list and kernels of their own (`coverage_creased`), whatever else lies in them. All others are drawn by kernels that know of one place a pixel: the larger shader alone, with no pixel that needed it, had cost every bent paint under light a fifth more.
- **A net covers all that its draws can touch,** strokes included. Whoever makes it puts a ring of triangles round each part, listed directly before the part's own: it lies over what is behind and under its own part. Otherwise the strip just outside a forearm would show the upper arm's light, along the contour where the eye looks. Outside all triangles the paint goes on as a triangle near by has it (of all of them the one it is least outside of, its smallest share being the largest; of two alike the later). That is there for roundings and not for use: a renderer that lists triangles by place may take another one farther out than two pixels.
- A triangle without area now, or with a corner that isn't finite, is left out. With none left, nothing is painted.
- The net never cuts and never draws: the outline alone is the edge.
- **A drawing brings its own net and paint.** A `PathSwitch` holds several drawings with their own coordinates at rest, so an alternate may name its own net, fill and stroke paint. Outline, net and paint then change on the same frame.
- A warp on the path would leave the net behind, so `rest` on a node with a warp is refused by name. Later the net's corners can go through the same warps.

It is a unit of a paint's use and not a kind of paint, so gradients, images, blurred pictures, the light below and the edge paint's grain all have it, on fills and on strokes. A shader of the package that asks for the place at rest reads the same thing.

### How it is drawn

**A frame at rest.** The drawing at rest is laid into a frame of its own whose pixels are about the output's. A pixel's place becomes a place in that frame, with parts of a pixel, and everything after that is the paint as it is: the paint is placed against that frame as against a real one, and its kernel takes a place that is no longer a whole number. So nothing is written twice, and paints that come later have it for nothing.

The frame is stretched as the net is on the whole: by the symmetric root of the mean of `J^T J` over the triangles, weighed by their area at rest, `J` being a triangle's map from rest to pixels. (The mean of `J` itself would vanish for a curled tail.) So where one map bends the whole net, a turned head's narrow width included, an image and a gradient are smoothed exactly as without a net. What it gives up is the difference between one triangle and the whole: at a pressed elbow an image is a little sharper than it should be, on stretched skin a little softer. The field below takes its pixel through the triangle itself, so a hard edge is one pixel wide everywhere.

**Finding the triangle.** The CPU turns each triangle into 12 floats (two of its three weights as forms of the pixel, and its corners in the rest frame) and lists them by cells of 8 or 16 pixels, by how small its triangles are. The kernel goes through its cell's list from the last and takes the first triangle that holds the pixel, up to a slack of 2^-12. An empty cell has the list of a filled one near by.

This is likely the dearer half: a figure of 5,900 triangles over 250 x 720 pixels has 18 in a cell of 16, about 10 tests of six floats before the hit, at every pixel of every draw that names the net. So it is kept replaceable. The record says nothing about who writes it, so a pass on the GPU can make the lists; and a place depends on the net and the pixel alone, so a pass can find it once and all the net's draws can read it.

**One net, many draws.** The net belongs to the step and is named by its content, so a part's skin, its three lights and its grain use one.

**Blurred pictures** at rest are read from their kept form alone, since the form on the frame's own pixels has no meaning there. One with a width of 0 along an axis has no kept form and is refused by name until layers are kept as cells (`render-research`).

## 2. The field paint

### What it means **[binding]**

    d(p) = sum over k of w_k d_k(p)  +  offset              how far p is from the border: below 0 in the light
    s(p) = sum over k of |w_k| s_k(p)  +  softness          how wide the edge is there, at least 0
    G(p) = sum over k of w_k grad d_k(p)
    r(p) = (|G| + e) / (sum over k of |w_k grad d_k| + e)   held to 1/8 .. 1;  e = 2^-10;  1 with fewer than two sets, or where `keeps_width` is off
    t(p) = d(p) / max(s(p) r(p), g(p) / 1024, 2^-20)        -1/2 where the softness begins on the lit side, 0 on the border, 1/2 where it ends

with `g` the change of `d` over the pixel along its slope: `|G|` through the pixel's own map, of a picture's own part of the pixel (below). The colour is that of a list of stops at `t`, the same meaning of `t` as the edge paint's.

- **The paint has lengths of its own.** Its pictures fill (0, 0) to (`width`, `height`), and `d_k`, `s_k`, `offset` and `softness` are lengths there, so slopes are about 1. `place` and the unit carry the picture and its lengths together: a light used at twice the size is twice as soft. Without a `place` they are the drawing's units, and `softness = .3` is what it is for the edge paint.
- `d_k` and `s_k` are channels of pictures of numbers, one set a lamp place. The weights are expected to add up to 1. Other sums make every edge narrower or wider by that factor. With all of them 0, `d` is `offset`: lit below 0, in shade above, the border's colour at exactly 0. So a light that goes out by its offset is no special case.
- **`r` keeps an edge as wide as asked while the light travels.** Between two lamp places the slopes of two distances partly cancel, and the edge would widen. Where one set counts alone it is 1, so a painting is shown exactly as it was baked.
- **Numbers that are no distances** (`keeps_width` off, `C2-rigs`' second use): the three slopes of a part's form as sets, the lamp's direction as their weights and `offset` where light turns to shade give `offset - n . L`, light from any side on a part that nobody painted under a lamp. Their slopes cancel by nature, so `r` stays 1.
- **A pixel shows the mean of the stops over itself:** over the stretch `g / max(...)` of `t`. So an edge of no width is a clean edge of one pixel at every size, and a warm seam thinner than a pixel becomes fainter and doesn't flicker.
- **A picture's numbers are read by the quadratic B-spline over 3 x 3 cells**: they are the spline's coefficients, which the bake fits. A cell may be about 6 pixels of a 1536-pixel drawing wide with no visible loss (`C2-rigs`' study: 8 rounds a sharp nose shadow a little, 12 visibly). A read is held to one cell inside the picture's edge: past it `d` and `s` are those of the nearest place inside, and for `r` so is `G`, or an edge would jump in width there. But `d` doesn't change past it, so a pixel beside the picture has `g = 0`, and one across its edge is worked out in two parts, each by its share: the stretch of `t` over what lies inside, and the held `t` past the edge (which still changes along the other axis). Until 2026-12-27 `g` had all of it everywhere, and a pixel beside the picture mixed stops that are nowhere in it: a field drawn small, or seen on a leaning card, was wrong there by 3 to 6 of 255 rms in the worst of the tests' scenes. So a bake gives one cell of margin on every side, and no border runs into what lies past it.
- **Any number of sets.** A set of weight 0 isn't read. The kernel has no limit; each set that counts costs its own reads, and weights from a lamp's place make two or three count.
- **Several borders** are several uses: the brightest light has channels of its own in the same pictures. A seam is a stop.
- **A soft edge's roundness is in its stops:** between two of them the colour goes straight. The author's side writes the Gaussian's profile as stops, for both ways to an edge.
- **Grain** moves the place where the stops are read: `t + strength (g - 1/2) (1 - 4 t^2)` within the edge, `g` the mean of an image's three colours. It is most on the border, nothing at the edge's two ends, and nothing at all, in length, where the edge is hard. It moves only a `t` between -1/2 and 1/2, and the moved one isn't held to that. `g` is read once a pixel. Past the image's edges it goes on as its ImagePaint says of its sides, as a form's strokes do, and one with alpha is refused at load.

With one set, weight 1, it is also a kept field with a ramp: tearing, a bevel, light that swells by its offset.

### The colour at `t`

One function in one file, `shaders/coverage2d/coverage2d_edge.slang`, with its twin on the CPU: list, `t`, the stretch of `t` that the pixel covers, and grain, to the colour. The edge paint calls the same. Colours above white (`brightness`) are the factor `C2-shapes-svg` gives every draw, behind this function. It is the gradient's list and its mean over a stretch, which exist.

### How it is drawn

A field is a rare paint, in the kernels that only its tiles run. Its sets are pictures in the step's table like a blurred one's cells: resident by name, uploaded once. What is kept is one 32-bit word a cell, the distance in the low half and the softness in the high one, made from the picture's channels when it is loaded. So a set costs nine words and four of its record a pixel, whatever the picture's channels are.

Sizes: 200 x 200 cells are 160 KB a set; a figure of five parts under four lamp places 3 MB a drawing.

## 3. The package

As built (schema 50); `package.fbs` and `resources.fbs` hold the words. A `RestMesh` is a definition, as a gradient is, with a `RestPlaces` resource (the corners at rest and the triangles) and `LinearTerm`s, a row a corner. `PaintUnit.Rest` is a use's unit, `Path2D.rest` names the net, and a `PathAlternate` may bring its own `rest`, `fill_paint` and `stroke_paint`; absent, the path's count.

- The net's own place counts nowhere: its corners are in the coordinates of each path that names it. Its corners are worked out once an instant, whoever paints with them.
- One colour everywhere lies on no net.
- A blurred picture's unit is `User` alone: it lies where its source lies. `Rest` for it waits for layers that are kept as cells.
- Of a form's paint at rest, the strokes and the pictures of heights lie there, the pictures through the use's `place`; the marks and the lamps are where they are now.

```
// FieldPaint, its FieldSet children (nodes, as a gradient's stops are, so that a weight is a property with tracks and
// expressions), FieldOffset, FieldSoftness, FieldWeight: written, in package.fbs (schema 46 on this branch).

/// ImageData (resources.fbs): `pixels` as today, or numbers. A number n is n / 65535; what 0 and 1 stand for is its user's.
table ImageData { width; height; pixels:[ubyte] (id: 2);
  numbers:[ushort] (id: 3);   // `channels` a pixel, rows from the top; `pixels` is then absent
  channels:ubyte (id: 4);     // 1 to 4
}
```

Settled with `C5-3d-content`: exactly one of `pixels` and `numbers`; what reads an image as colour refuses one of numbers by node.

Refused at load, by node: a mesh or a set without its resource; terms with another number of rows than corners, a corner index past the last, a place that isn't finite; a channel the picture doesn't have; ends that aren't in order; a unit `Rest` where no net is named, or under a `WarpClip`; a `rest` that is no `RestMesh`; either paint on an in-world card, until cards are drawn by the 2D function. A weight, offset or softness that isn't finite at an instant paints nothing there.

## Order of work

1. Both executors on the frame's description: the frame at rest, then the field, then the grain. Hand-made frames in the tests of the 2D function.
2. The field in the package: schema, evaluator, writer. `C2-shapes-svg` starts its entries from this page.
3. The mesh in the package, once `c3/core`'s `LinearTerm` can be merged.
4. Times on the L4, then what they ask for.

## What must be true at the end

- The CPU and both GPUs agree on every pixel, bit for bit, in the 2D function's test battery: every kind of paint at rest, folded nets, pixels outside of a net and on its seams, one to five sets, hard and soft edges, grain.
- A net that isn't bent, turned and stretched unevenly included, shows what the paint shows without one, to a code of 255.
- On `C2-rigs`' portrait, the lamp travelling over its four painted places: one light at every moment, no double exposure, an edge at the nose no wider than 1.5 pixels, seen as a film.
- A frame without these paints costs what it costs now.
- Measured on the L4 at 1080p and 4K: 40 lights of 2% of the frame each with two sets counting; an arm of 550 triangles with an image, three lights and grain; and the full shot of the purpose, three figures near and three far, its triangles listed by the CPU.

## Later, behind these

- **Tiles where a light is surely whole or gone** can be drawn as one colour, from the least and the most of each set's cells. A light usually covers a whole part and is clear over most of it.
- **The lists of triangles on the GPU.**
- **A picture on each side of the border** (a painting in light, one in shade), as two optional uses of a paint. Until then it is two draws, the second under the first's light as its mask.
