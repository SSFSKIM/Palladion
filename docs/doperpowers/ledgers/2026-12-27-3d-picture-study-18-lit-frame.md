# The 3D picture, study 18: what a frame costs beside its light

Trial on the 52nd's landing head, 85cd397a3b, not a patch for landing.
**Do not subtract the savings promised in [study 16](2026-12-26-3d-picture-study-16-lit-films.md) again.**
The landing already finds material points inside the author's kernel, runs separate kernels for edges and whole pixels, sorts the shutter's tiles, and can write the codes from that fold.

## What is paid for twice

Follow one opaque pixel in an author's material, far from an edge, in a moving view.
Count the logical image bytes at each step, not transactions at memory. A hit in cache, compressed depth, a clear or a second fragment can all make these very different.

| first view | reads | writes | why another pass comes here |
|---|---:|---:|---|
| Raster | – | 32 | four ids, four depths |
| From the triangle to a surface | 16 | 16 | depth, normals, triangle, cover |
| Which material | 16 | tile | the surface gives the draw and the draw the code |
| The author's answer | 16 | 16 | the surface again, then the triangle for the point |
| Which motion | 16 | 12 | the surface again, for the draw and depth |
| Shading | 32 | 20 | the same surface, the material beside it; scene and shown light, edge address |

192 bytes, before any light inputs, tables, vertex data, motion search, glass, shutter reads, effects or output. Of these, removing a per-pixel question (such as which material) saves a walk through several tables as well. Repacking a texture alone doesn't. All four reads of the surface have a use: the triangle alone says neither the point on it nor which draw wears which look.

**Motion.** On a tile with parts moving apart, the first search (`csSearch`) finds the visible place at each instant to open tiles behind it. It leaves **one bit per tile**, no place. The picture asks again (`csGeneral` or `csGlass`), and at pixels with too much contrast for one read, `csPlaces` can ask at four places. The latter are not always the same question. A transparent layer can have another motion; a changing overlay can call for different instants. The first search and the ordinary pixel share a question when their instants and starts match. A record of an answer needs at least its source view, place and whether the search missed; the general path may need the speed and depth too. Merely storing the label of a thing that crosses the tile doesn't say if this ray sees it.

**Effects.** Where an author samples neighbouring pixels the display-linear picture has to exist before that code. Eight bytes to write, eight for each later pixel read, before a filter's other taps. The effect goes before what is fixed to the frame, which is why an overlay cannot simply be burned in first. A point effect can instead be part of output. See [the contracts, section 2](../specs/2026-12-24-c12-3d-picture-design.md).
