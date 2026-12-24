# Light worked out from a form and a lamp (C2, engine half)

Child of `C2`, on `2026-12-24-c2-rest-and-field-paint-design.md` (the place at rest, the field paint, the colour at `t`). Written and built by `light-transport`, 2026-12-24, after `C2-shapes-svg`'s proposal, which `C2-rigs` seconds: the form comes from the pose and not from a baked picture. `C2-shapes-svg` writes the author's side, `C2-rigs` the forms that a rig knows by itself.

## Purpose

The owner took the first scholar shot as the painterly target (2026-12-24: "does reach the bar"). Nobody drew its light. Each part has a **form**, a few balls and tapered capsules between its joints, melted together, and the light is what that form gives under a lamp: a few flat shapes cut where the form turns away, edges broken by the brush's hairs, strokes that stick to the part. Lamp and figure move freely, and nothing is painted twice. `s2_light.py` of that shot is the reference for what follows; the names in brackets are its own.

## 1. The form

A form is a list of pieces in the part's own coordinates, `z` towards the viewer in the same unit. Its height at a place is what the pieces give, taken in their order:

- **A capsule** from (x, y, z, r) to (x, y, z, r), a ball where both ends are one, with a flattening `f`. At a place, `c` is the nearest point of the line between the ends (across the line's length, not the cone's), `r` and `z` go straight along it, `d` is the distance to `c`:

      v = z + f sqrt(r^2 - d^2)        up to d = 4 r / sqrt 17, where the slope is 4 f; from there on straight, with that slope

- **Melting** with what came before, `m` the form's width of it (0: the higher one counts):

      h = max(h, v) + max(m - |h - v|, 0)^2 / (4 m)

- **A swell** (a dent where `height` is negative) adds `height (1 - d^2 / r^2)^3` within `r`.

**[binding]** The form is worked out at the pixel, in closed form: height, slope and curvature together. So a light's edge is as fine as the picture at every size, and its softness is known in pixels.

A **picture at rest** (normals and height as numbers, read as a field's sets are) is a second source for the same lights, for a face with fitted normals and for hands, whose form is swelled from their outline. It is not in the first build; the paint's record leaves room for it.

## 2. The paint

`FormPaint`: a base colour, and over it a list of lights, laid over one another in their order. All in one paint, because the form is the dear part and all its lights share it, and because colours laid as separate shapes would each show the ground a little along the outline.

For a light, `n` the form's normal (-slope, 1) / |..|, `P` the place with the form's height:

    q = n . (L - P) / |L - P|      a near lamp at L, in the part's own coordinates
    q = n . D                      a far one: D is a direction times its strength (moonlight, the table's warm bounce)
    t = (at - q) / max(softness, g / 1024, 2^-20)      g: how much q changes over the pixel
    colour = the list of stops at t, mean over g / max(..), with grain          (the field paint's, by the same function)
    share  = clamp(gain / (1 + (|L - P| / reach)^2) - cut, 0, 1)                1 without a reach
           x clamp((1 - n.z - from) / (to - from), 0, 1)                         only for a rim

- `at` and `softness` are in `q`: the scholar's seam, light and hot light are three lights at -.02, .20 and .80. Their three shares fall off one after another with the distance, so weak light goes through the seam's colour and not through grey.
- The stops carry the profile and the opacity, as for every edge.
- `L`, `at`, `softness`, `gain` and the pieces are properties: a flickering flame is `gain`.
- The lamp's place is C4's `PlaceIn` (the lamp's node in the part's own space). The light is worked out in the part's space, so a part that is squashed as a whole takes its light with it.

**Strokes.** One image, placed at rest or on the part: red and green are the way from a place to the middle of the stroke that covers it (128 is none, 127 more is `stroke_reach`, along the drawing's axes), blue is the hairs. The normal that the lights read is (1 - `stroke_share`) of the place's own and `stroke_share` of the middle's (.55), as long as that comes out: a stroke then has almost one light, and a border runs along strokes. Bent with the part's net, the way is turned with it. Blue is every light's grain. Seen small, the image's own smoothing takes the way to 0 and the hairs to even, so a far figure is smooth and doesn't flicker. The colour that a stroke carries by itself is a draw of its own over the part, as paper grain is.

## 3. How it is drawn

A rare paint: record, list of pieces by cells of 16 pixels, and the lights, in the step's paint table; the CPU lists for a cell those pieces that can reach the form's surface there (a piece that lies more than 2 m under another all over the cell can't), strokes' reach included. The kernel goes through the cell's pieces twice, at the place and at the stroke's middle, then through the lights. Expected on the L4: about 100 operations a piece, 5 to 10 pieces a cell, about 60 a light: some 1,500 a pixel with strokes, 0.1 to 0.2 ms for a figure that covers a quarter of a 1080p frame. To be measured.

If the kernel's registers grow, forms get a kernel of their own; tiles are already sorted by what they hold.

## 4. Next on the same forms: shadows and contacts

A head's hard shadow on the sleeve, and the soft dark where one part lies on another, need the height of the whole figure in one space. The plan, timed before it is fixed: the figure's parts, drawn in paint order by this same 2D engine at half size, with the height as their colour (a layer; the coverage, the order and the clips are then the picture's own); a march from each place towards the lamp over it [`_march2`]; the height smoothed, less itself, for contacts. A light names whether it is shadowed, and takes the result as a factor of its share. Nothing in section 2 changes for it.

## 5. The package

After `c3/core`, one schema step with `RestMesh`. A form's pieces are nodes under it, as a field's sets are, so that their numbers are properties with tracks and expressions.

```
/// A part's form under light. A definition: it draws nothing.
table Form { melt:double; }                    // children: FormPiece, in their order
enum FormShape : ubyte { Capsule = 0, Swell = 1 }
table FormPiece { shape:FormShape; flat:double = 1; }
//   properties FormFrom, FormTo: x, y, z, r (a Swell: FormFrom's x, y, height, r)

table FormPaint {                              // children: FormLight, in their order
  form:uint;                                   // a Form
  strokes:PaintUse;                            // an ImagePaint, unit User or Rest
  stroke_reach:double; stroke_share:double;
}
//   property Color: the base (its alpha counts)

table FormLight {
  stops:uint; from:double = -.5; to:double = .5;     // as a FieldPaint's; a StopList under it or named
  far:bool;                                          // the lamp is a direction
  reach:double; cut:double;                          // 0: no fall-off
  rim_from:double; rim_to:double;                    // 0, 0: everywhere
  grain:double;                                      // of the strokes' blue
}
//   properties LampPlace (x, y, z), LightAt, LightSoftness, LightGain
```

Refused at load, by node: a form without pieces; a flattening that isn't above 0; a negative melt, reach or share; ends out of order; a strokes' image without a reach. Numbers that aren't finite at an instant paint the base alone.

## What must be true at the end

- The CPU and both GPUs agree on every pixel, bit for bit, in the 2D function's battery: capsules, balls, swells, melted and not, with and without strokes, bent by a net, near and far lamps, rims, seen large and small.
- Against `s2_light.py`'s own numbers for the scholar's body and head at three lamp places: `q` within .02 everywhere but at outlines and where a piece turns straight (that file smooths its height by a pixel and takes slopes by differences).
- The scholar's still, drawn by the engine from the same forms, palette and strokes, beside the owner's film: same shapes of light, looked at large.
- A figure of 40 pixels shows no flicker while the lamp moves.
- Measured on the L4: one figure of a quarter of the frame, and the full shot of three near and three far, at 1080p and 4K; frames without forms cost what they do now.
