# PDL — the replayable 2D display list

`S1` defined this format so that every candidate renderer and its 2D coverage reference
render the same file (`spike/s1`, `spikes/s1/common/PDL-FORMAT.md`; this is that text,
kept here unchanged in substance). The reference harness reads it
(`include/palladion/reference/pdl.h`) and its fixture generators write it
(`fixtures/pdl.py`); a renderer under test keeps its own reader (`perf/tools/pdl/` for
Tier 0). The exact-area reference renders the subset named at the end.

Version 2 adds one paint kind for solid RGB values between byte codes,
for example a continuous concentration indicator. The evaluated overlay
exporter emits v1 unchanged when all paints fit, including non-integral
opacity. In a mixed v2 file only the off-grid solids need the new kind.
Older readers reject the version rather than judge rounded colours.
The magic and record sizes stay the same.

## Semantics

- **Canvas.** Logical units, y down, origin top-left (SVG convention). Workloads use a
  1920 x 1080 canvas. A render preset picks a scale `s` (pixels per unit): 1080p is
  `s = 1`, 4K is `s = 2`. Pixel `(i, j)` covers `[i, i+1) x [j, j+1)`; its centre is
  `(i + 0.5, j + 0.5)`.
- **Frames.** `frame_count` frames at `fps`. Geometry, paints and the node tree are static;
  per-frame animation is carried only by the group table (one affine matrix and one opacity
  per group per frame).
- **Transforms.** Matrices are SVG order `[a b c d e f]`: `x' = a x + c y + e`,
  `y' = b x + d y + f`. The device transform of a draw at frame `f` is
  `S(s) * G[f][group] * local`, where `S(s)` scales by `s`.
- **Draw opacity** = `node.opacity * G[f][group].opacity`; it multiplies the paint's alpha.
  **Layer opacity** = `layer.opacity * G[f][layer.group].opacity` (so a layer can be faded by
  animating its group).
- **Colour.** sRGB-encoded, straight alpha, `r g b a` order. Channels are
  8-bit codes divided by 255, or normalized float32 for paint kind 3. All blending,
  antialiasing coverage and gradient interpolation happen in sRGB-encoded values
  (no linearisation), premultiplied, source-over (Phase 1 Decision Record: 2D layers blend
  in sRGB-encoded values). Gradients interpolate premultiplied colour.
- **Paint evaluation** happens at pixel centres in device space (the inverse of the draw's
  device transform maps the pixel centre into path-local space; the gradient transform maps
  gradient space into path-local space).
- **Fills.** Paths are flattened by the consumer (each candidate uses its own flattener and
  reports its tolerance). An open subpath is implicitly closed for filling. Fill rule
  per draw: nonzero or even-odd.
- **Strokes** are expanded to fill outlines by the builder (nonzero). `flags` bit 0 marks a
  stroke-derived draw and `stroke_width` keeps the original width, for information only.
- **Layers.** `PUSH_LAYER ... POP_LAYER` brackets an isolated group: its content composites
  into a transparent layer, then, in SVG order: `filter`, then `clip`, then `opacity`, then
  source-over onto the parent. Layers may nest; the workloads nest at most 2 deep.
  - `filter = 1` Gaussian blur of the premultiplied layer, standard deviation
    `sigma * s` pixels.
  - `filter = 2` drop shadow: `shadow = gaussian(layer alpha, sigma * s) * shadow_rgba`
    (shadow colour premultiplied by its own alpha), translated by `(dx, dy) * s` pixels,
    composited *under* the layer content (as SVG `feDropShadow`). A fractional offset is applied
    by bilinear sampling: `shadow_out(p) = bilinear(shadow, p - (dx, dy) * s)`.
  - Gaussian: separable, kernel radius `ceil(3 * sigma_px)`, weights `exp(-x^2 / (2 sigma^2))`
    normalised to sum 1, transparent outside the image, computed in float. Every candidate
    uses this definition, so filtered outputs are comparable.
  - `clip_path != 0xFFFFFFFF`: the layer is multiplied by the coverage of `clip_path`
    (fill rule `clip_rule`) under device transform `S(s) * G[f][group] * clip_local`.
- **Background**: the frame starts as the opaque header `background` colour.

## Binary layout (little-endian, every section 4-byte aligned)

Header, 64 bytes:

| off | type | field |
|---|---|---|
| 0 | char[4] | magic `"PDL1"` |
| 4 | u32 | version = 1 or 2 |
| 8 | f32 | width (units) |
| 12 | f32 | height (units) |
| 16 | u32 | frame_count |
| 20 | f32 | fps |
| 24 | u32 | n_verbs |
| 28 | u32 | n_points |
| 32 | u32 | n_paths |
| 36 | u32 | n_stops |
| 40 | u32 | n_paints |
| 44 | u32 | n_nodes |
| 48 | u32 | n_groups |
| 52 | u32 | flags (0) |
| 56 | u8[4] | background rgba (alpha must be 255) |
| 60 | u32 | reserved (0) |

Sections follow in this order:

1. **verbs**: `u8[n_verbs]`, then zero-padded to a multiple of 4.
   `0 MoveTo` (1 point), `1 LineTo` (1), `2 QuadTo` (2), `3 CubicTo` (3), `4 Close` (0).
2. **points**: `f32[2 * n_points]` (x, y), path-local units.
3. **paths**: `n_paths` x 32 bytes: `u32 verb_start, u32 verb_count, u32 point_start,
   u32 point_count, f32 bbox[4]` (minx, miny, maxx, maxy of the control points, local).
4. **stops**: `n_stops` x 8 bytes: `f32 offset, u8 rgba[4]`.
5. **paints**: `n_paints` x 72 bytes:
   `u32 kind` (0 byte solid, 1 linear, 2 radial, 3 float solid in v2 only),
   `u8 rgba[4]` (colour for kind 0; ignored for kind 3),
   `f32 geom[6]` (linear: `x0 y0 x1 y1 0 0`; radial (SVG two-point conical):
   `cx cy r fx fy fr`; float solid: `r g b a 0 0`, each colour and alpha
   finite and in [0, 1]), `f32 xform[6]` (gradient space -> path-local),
   `u32 stop_start, u32 stop_count, u32 spread` (0 pad, 1 reflect, 2 repeat), `u32 pad`.
6. **nodes**: `n_nodes` x 64 bytes, preorder; `u32 type` at offset 0.
   - `type 0 DRAW`: `u32 path, u32 paint, u32 fill_rule (0 nonzero, 1 even-odd),
     u32 group, f32 local[6], f32 opacity, u32 flags, f32 stroke_width`, 8 bytes pad.
   - `type 1 PUSH_LAYER`: `u32 group, f32 opacity, u32 filter (0 none, 1 blur,
     2 drop shadow), f32 sigma, f32 dx, f32 dy, u8 shadow_rgba[4], u32 clip_path,
     u32 clip_rule, f32 clip_local[6]`.
   - `type 2 POP_LAYER`: no fields.
7. **groups**: `frame_count * n_groups` records of 28 bytes, frame-major
   (`index = f * n_groups + g`): `f32 m[6], f32 opacity`. Group 0 is the identity at
   opacity 1 in every frame.

A file ends exactly after the groups section. Readers must reject a file whose size
disagrees with the header.

Optional sidecar `<name>.pdl.json`: provenance (sources, licences), counts, render presets,
and anything a consumer may want to print; never needed to render.

## What the exact-area reference renders

`pld-exact` (`include/palladion/reference/exact.h`) renders solid paints, both fill rules,
draw and group opacity, and layers without a filter or a clip (an isolation group with an
opacity). It refuses a list with a gradient paint, a layer filter or a layer clip rather
than render it approximately: those are `C2`'s to add, together with their self-tests.
