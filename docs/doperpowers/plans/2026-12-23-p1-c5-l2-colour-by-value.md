# C5 L2: a surface's colour by value

Part `L2` of `docs/doperpowers/specs/2026-12-23-c5-3d-light-design.md`. It holds the design, the exact schema part for the one change of schema 41 (palladion-e4 gives the number and lands it), and what is built on branch `c5/surface-value`.

## What an author writes

Names agreed with C3-Manim-Advisor (2026-12-23).

| Written | Means |
|---|---|
| `ParametricSurface(fn)` | coloured by its height with the palette `lagoon`: the default, as the owner chose |
| `color=BLUE` | one colour. With `color_by=`, `palette=` or `color_range=` beside it, refused |
| `color_by="height"`, `"x"`, `"y"` | the surface's own coordinate, before its transform, so the colour moves with it |
| `color_by=lambda u, v: …` or `lambda x, y, z: …` | a formula, by the number of its arguments; it may read `time()` and trackers. Not built: refused at the author's line |
| `palette=` a name, `[c0, c1, …]`, `[(c0, v0), …]` | mixed in OKLab. Pairs place a colour at a value |
| `color_range=(low, high)` | what the palette's ends mean. Not stated, the build finds one range for the scene |
| `Mesh(..., values=, colors=)` | a number, or a colour, for each vertex |

Later, on 3D axes, "height", `color_range` and the value of a pair are the axes' own numbers. Manim's names map onto these: `set_fill_by_value(axes, colorscale=, axis=)` is `palette`, `color_by` and the axes' numbers; `set_color_by_gradient` is `color_by=lambda u, v: u`; `checkerboard_colors=` waits for the Manim classes.

## Decisions

- **The colour is found at every fragment, not at every vertex.** A palette has kinks and hard stops, and between two vertices only a linear mix of their colours would be drawn: a peak that lies inside a cell loses its colour, and level lines turn into zigzags. The value is what varies smoothly, so the value is carried and the palette read from it. The shading in compute (`L3`) wants the same: a surface point, its value, one read of a table.
- **A coordinate costs no vertex data.** The object-space x, y or z of a point is linear over a triangle, so the vertex shader gives its place on the palette as one interpolated number, exact at every fragment. It is taken before the model, so a surface flattened to a sheet keeps its colours. This covers the default. Only a formula, and a mesh's values, need a number stored for each vertex.
- **The palette ends on the CPU as a table**, as a 2D gradient's does: 256 even places in linear light, from the same `StopList` and the same mixing code (`cpp/scene`'s `stop_colours.h`, moved from `coverage2d`). A hard stop is one step of the table wide.
- **One range for the whole scene**, by area: 3% of the area below it and 3% above, over the frames that show the surface (up to 31 of them, spread over those alone, however many other surfaces the scene has: one frame's own package leaves those out). Where one number has nearly all of the area, the range is from the least to the greatest; where it is no wider than rounding leaves of one number, for the surface's size, the surface has the palette's middle colour. A range per frame would make the colours pump, and plain extremes would let one pole take the whole palette. It is found at build and stored in the package, so every host draws one range, and a colour bar can read it there.
- **Stops are constants of the surface, not nodes.** Nobody asked to animate a palette. If someone does, a `StopList` node can be named beside `palette`.

- **Both sides are drawn by default.** `ParametricSurface` has `double_sided=True`: a formula's surface is usually open, and Manim's are seen from both sides. It is a change of look with one visible effect: a closed translucent surface now shows its back. `Mesh` keeps `False`.

## Schema part (for schema 41)

As it stands on the branch, in `cpp/ir/schema/`:

- `common.fbs`: `enum SurfaceValue : ubyte { X = 0, Y = 1, Z = 2, Formula = 3, Vertex = 4 }`, and `PropertyId.ColorByShare = 35`: one component, 1 when unset, animated as any property is. It is how much of the surface's colour is `color_by`'s, the rest being `BaseColor`'s, mixed in linear light. A surface without `color_by` has none.
- `package.fbs`:
  - `struct PaletteStop { place:double; color:Vec3; }`, sRGB-encoded.
  - `table ColorBy { value:SurfaceValue (0); formula:uint = 0xFFFFFFFF (1); palette:[PaletteStop] (2); interpolation:Interpolation = OkLab (3); automatic:bool (4); low:double (5); high:double (6); }`.
  - `Surface.color_by:ColorBy (id: 3)`; absent is today's BaseColor.
  - `struct ColorRange { node:uint; low:double; high:double; }` and `Baked.color_ranges:[ColorRange] (id: 8)`, by node, one for each `automatic`.
- `resources.fbs`: `MeshData.values:[double] (id: 4)`, one a vertex or empty; `MeshData.colors:[float] (id: 5)`, linear r, g, b a vertex or empty.
- `snapshot.fbs`: `table ValueColor { value:SurfaceValue (0); low:float (1); high:float (2); stops:GradientStops (3); share:float (4); }` and `Material.color_by:ValueColor (id: 4)`. `GradientStops` is schema 40's.

Rules:

- `formula` is an expression sink of two parameters (`direct_refs` in `validate.cpp`), present exactly for `Formula`, and `Formula` needs a `ParametricSurface`, `Vertex` a mesh with `values`.
- Places never fall and lie in [0, 1] (two at one place are a hard edge), colours are in [0, 1], a palette has one stop at least, `low` and `high` are finite, and zero when `automatic`. `low > high` turns the palette round. Refusal: `SURFACE_COLOR_INVALID` (`c5.toml`).
- Canonical form: a frame's `share` is over 0 and at most 1. At 0 the frame holds no `ValueColor`; at 1 its `base_color` holds zero r, g, b. A colour nobody sees then changes no key. The frame hash gains bytes only when the member is present, so every other draw keeps its hash.
- A mesh with `colors` and a `color_by` is refused: each says the whole colour. Where a colour for each vertex takes BaseColor's place, a frame's `base_color` holds zero r, g, b, as at share 1.
- An `automatic` surface without its row in `color_ranges` is refused by `finish`, as a Morph without its bake is.

Who reads it: `pld_eval` (the evaluator, and the bake in `color_range.cpp`), `pld_scene` (the frame description, its hash, the bridge), `view3d` and `tier1` (the draw record), and the SDK.

In the same change, and not in the branch:

- **Lines on the surface.** The picture the owner chose has thin parameter lines. `table SurfaceLines { u:uint (0); v:uint (1); color:Vec4 (2); width:double (3); }` as `Surface.lines (id: 4)`: `u` and `v` lines across the domain, `width` in frame units, as `StrokeWidth` is, so that 4K and 1080p show the same lines, and `color` sRGB-encoded with straight alpha. The SDK writes no lines by default until they are drawn, since the build refuses what it does not draw. The fragment needs (u, v), which `L3`'s triangle fetch gives from the vertex number.

## Built, and open

Built on the branch: X, Y and Z on formula surfaces and on meshes, in both renderers; the bake of the range; the palettes; the names above. `set_fill` on such a surface gives it one colour, and `animate.set_fill` goes there by `ColorByShare`, from 1 to 0.

Refused by name until built: `Formula`, a mesh's `Vertex` values, and its colours. The number a vertex carries can come two ways: as a fourth output of the surface's kernel, which both emitters and the tape must learn; or as a second kernel over the same grid whose first output is the value, which needs no new code generation and evaluates the shared part of the formula twice. The first is right if `L3` keeps the pre-pass.
