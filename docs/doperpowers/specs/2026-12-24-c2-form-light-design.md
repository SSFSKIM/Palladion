# Light worked out from a form and a lamp (C2, engine half)

Child of `C2`, on `2026-12-24-c2-rest-and-field-paint-design.md` (the place at rest, the field paint, the colour at `t`). Written and built by `light-transport`, 2026-12-24, after `C2-shapes-svg`'s proposal, which `C2-rigs` seconds: the form comes from the pose and not from a baked picture. Read by both, by `palladion-architecture-design` and by an independent reviewer the same day; their changes are in. `C2-shapes-svg` writes the author's side, `C2-rigs` the forms that a rig knows by itself.

## Purpose

The owner judged the first scholar shot as reaching the bar as one reference sample of painterly 2D (2026-12-24: "does reach the bar"). That probe exposed what the engine lacked: general 2.5D form-lighting primitives (`Form`, `FormLamp`, `FormPaint`, `FormLight`) so an author can give any drawing a **form** (balls, tapered capsules, swells, or a height picture, melted together) and drive multi-stop light response, textured edges, and rest-space strokes from moving lamps — while keeping full control over arbitrary palettes, profiles and hand-drawn light shapes. `s2_light.py` of that sample served as the initial calibration probe (the names in brackets are its own), never as a single fixed style or ceiling.

## 1. The form

A form is a list of pieces between **marks**. A mark is a place, a height and a radius (x, y, z, r) in the part's own coordinates, `z` towards the viewer in the same unit; pieces that meet share one, as an upper arm and a forearm share the elbow. The height at a place is what the pieces give, taken in their order:

- **A capsule** between two marks, a ball where both are one or lie over each other (the one that stands nearer to the viewer), with a flattening `f`. At a place, `c` is the nearest point of the line between the marks across the drawing's plane, `d` the distance to it, and `z` and `r` go straight along the line, rounded into the ends:

      v = z + f sqrt(r^2 - d^2)              up to where that falls with 2.25 f, at d = .91 r
      v = z + f (2.462 r - 2.25 d)           from there on: the same line straight on

  The rounding is a parabola as long as the larger radius (at most half the line) to both sides of an end. Without it the slope of a tapered or tilted capsule would jump at its ends, and light would step across the elbow. The outer slope (`2.25 f`, initially calibrated beside the scholar sample's `2.2`) governs how light falls off past the core of a capsule onto hems and corners; authors remain free to shape arbitrary surfaces via `Picture` forms, swells and custom stops.
- **Melting** with what came before, `m` the form's width of it (0: the higher one counts):

      h = max(h, v) + max(m - |h - v|, 0)^2 / (4 m)

- **A swell** (a dent where it is negative) adds its mark's `z` times `(1 - d^2 / r^2)^3` within `r` (calibrated, for example, so a radius of `1.9 r` matches a Gaussian hollow like `exp(-d^2 / r^2)` in the initial sample).
- **A picture**: a height at rest, one channel of a picture of numbers read as a field's set is (quadratic spline, one cell of margin). It fills (0, 0) to (`width`, `height`) at its `place`, 0 and 1 stand for `low` and `high`, lengths, to which its mark's `z` is added; its slope is turned by the bend where the part has a net. It melts as a capsule does. This is what a hand is (its form is swelled from its outline) and a face with fitted normals. A picture has no edge: outside of itself it goes on as at its margin, so its pieces come first and capsules melt onto it.

A piece with a mark whose radius is below 0 isn't there (a picture's is not read). **[binding]** The form is worked out at the pixel, in closed form: height, slope and curvature together. So a light's edge is as fine as the picture at every size, and its width in pixels is known.

## 2. The paint

`FormPaint`: a base colour, and over it a list of lights in their order. All in one paint, because the form is the dear part and all its lights share it, and because colours laid as separate shapes would each show the ground a little along the outline. Several paints may name one form: skin, hair and cloth are palettes on one body, and a fold is a drawn shape with the same form and fewer lights.

For a light, `n` the form's normal (-slope, 1) / |..|, `P` the place with the form's height:

    q = n . (L - P) / |L - P|      a near lamp at L
    q = n . D                      a far one: D is a direction times its strength (moonlight, the table's warm bounce)
    t = (at - q) / max(softness, g / 1024, 2^-20)      g: how much q changes over the pixel
    colour = the list of stops at t, mean over g / max(..), with grain          (the field paint's, by the same function)
    share  = clamp(gain fall - cut, 0, 1)    fall = 1 / (1 + (|L - P| / reach)^2), 1 without a reach
           x clamp((1 - n.z - from) / (to - from), 0, 1)                         only for a rim
    laid over what is there, or added to it

- `at` and `softness` are in `q`, set freely per light: for example, in the scholar sample a seam, main light and hot light sit at -.02, .20 and .80, falling off one after another with distance so weak light passes through the seam's colour rather than grey. Authors choose any number of lights, stops, profiles and palettes (or mix with hand-drawn light shapes).
- The stops carry the profile and the opacity, as for every edge. Stops the other way round light what is turned from the lamp: the flame through an ear, added.
- What a rig or a flame moves is a property: marks, melting, the lamp's place, reach and gain, a light's `at`, `softness` and gain.

**One lamp, one plane [binding].** A lamp is a node of its own that lights name, so the engine knows that the lights of forty parts are one flame. The evaluator takes its place into each part's coordinates, a far one's direction likewise. Every `z`, of marks and of lamps, is a height over the plane of the picture in the units of its own node: under a map with an area `A`, it counts sqrt |A|. So a head that is 150 over the table is that for its light and, in section 4, for its shadow on the sleeve. The light is worked out in the part's space: a part that is squashed as a whole takes its light with it.

**Strokes.** One image, read as numbers from its bytes, placed at rest or on the part: red and green are the way from a place to the middle of the stroke that covers it (128 is none, 127 more is `stroke_reach`, along the drawing's axes), blue is the hairs. An image with alpha is refused, since its holes would be numbers too. The normal that the lights read is (1 - `stroke_share`) of the place's own and `stroke_share` of the middle's (.55), as long as that comes out: a stroke then has almost one light, and a border runs along strokes. Bent with the part's net, the way is turned with it. Blue is every light's grain. Seen small, the image's own smoothing takes the way to 0 and the hairs to even, so a far figure is smooth and doesn't flicker. The colour that a stroke carries by itself is a draw of its own over the part, as paper grain is.

## 3. How it is drawn

A rare paint: record, list of pieces by cells of 16 pixels, and the lights, in the step's paint table. The CPU goes through a cell's pieces in their order with the least and the most that the height can be there: what comes in more than `m` under it is left out, and what comes in more than `m` over it takes all before it out. Both are exact, swells or not. A stroke's reach joins the lists of the cells it can lead to. The kernel goes through its cell's pieces twice, at the place and at the stroke's middle, then through the lights. Expected on the L4: about 100 operations a piece, 5 to 10 pieces a cell, about 60 a light: some 1,500 a pixel with strokes, 0.1 to 0.2 ms for a figure that covers a quarter of a 1080p frame. **Measured** (b0245590e, L4, clocks held): the scholar's frame 150, all parts with their lights and strokes, filling the frame: 0.78 ms for the whole 2D node at 1080p, 0.55 of it colouring, and 1.45 at 4K; six such figures, three near and three far, 2.2 and 3.7 ms. Frames without forms, painted at 4K with images and blurs, lose 0.2 of 4.9 ms in the kernel for rare paints, which now also holds nets, fields and forms (2 to 4 %, three runs in turn). Later: these three in a kernel of their own, for the tiles that have them.

If the kernel's registers grow, forms get a kernel of their own; tiles are already sorted by what they hold.

## 4. Later on the same forms: the shadow of part on part

`cinematic-2d` drew the shot without it (2026-12-24): 1.9 % of the picture changes, on the chest under the beard, the sleeve and the far shoulder. It gives depth where the lamp is lifted, and comes after edges and strokes; until then an author lays such a shadow as a drawn shape on the part. The dark at contacts changed 0.1 % and is dropped.

It needs the heights of the whole figure, each part inside its own outline. Two ways are timed before one is fixed: the line from a place to the lamp against a picture of the figure's heights at half size, drawn by this same 2D engine from the same parts in paint order; and the same line against the pieces themselves, which has no steps but doesn't know the outlines. What holds for either:

- Where two parts share a pixel its height is one of theirs, never a mean of both. A mean would stand up as a wall along every outline.
- Its lengths are the figure's, not pixels, so 1080p and 4K show the same shadow.
- It is a factor of a light's share, by the light's `shadowed` from 0 to 1, and is read half the way to the stroke's middle, so its edge is painted too.

## 5. The package

One schema step, on the 49th's line. `ExprRef` holds any number of outputs already, so nothing here waits for `c3/core`; `RestMesh` follows it.

```
/// A part's form under light. A definition: it draws nothing. `values` gives 4 numbers a mark, x, y, z, r, in their order.
table Form { pieces:[FormPiece]; values:ExprRef; }          // property FormMelt
enum FormShape : ubyte { Capsule = 0, Swell = 1, Picture = 2 }
table FormPiece {
  shape:FormShape;
  from:uint; to:uint;            // marks; a ball: the same; a Swell and a Picture: `from` alone
  flat:double = 1;
  picture:ResourceRef; channel:ubyte; place:Affine2D; width:double; height:double; low:double; high:double;
}

/// Where light comes from, for the forms of a drawing. A definition with a place, as any node has one: a near lamp is at
/// its node's origin, z a height over the picture; a far one's direction is its Translation, times its strength.
enum FormLampKind : ubyte { Near = 0, Far = 1 }
table FormLamp { kind:FormLampKind; }                       // properties LightGain, LampReach (in its own units; 0: no fall-off)

table FormPaint {                              // children: FormLight, in their order. Property Color: the base
  form:uint;                                   // a Form
  strokes:PaintUse;                            // an ImagePaint, unit User or Rest
  stroke_reach:double; stroke_share:double;
}

table FormLight {
  lamp:uint;                                   // a FormLamp
  stops:uint; from:double = -.5; to:double = .5;     // as a FieldPaint's; a StopList under it or named
  cut:double;
  rim_from:double; rim_to:double;              // 0, 0: everywhere
  grain:double;                                // of the strokes' blue
  add:bool;                                    // later: a picture that is one more factor of the share
}                                              // properties LightAt, LightSoftness, LightGain (times the lamp's own)
```

How it is evaluated:

- **A form's marks are its node's geometry step**: `values` is one program, evaluated once an instant however many paints name the form, and only while what it reads varies. A `FormPaint`'s user waits for that step, the lamps' places and its lights' properties.
- **A lamp has no property for its place.** Its node is moved, parented to a hand or a flame, animated and read as any other. The way into a part is that of a `SoftPicture`'s source: both places in the world, as one map. A height, a reach and a far lamp's direction count sqrt |A| of the maps they go through. With C4's layers in scenes this becomes its `place_in(lamp, part)`, whose reasons a paint is refused by.

Refused at load, by node: a form without pieces, or a mark that `values` doesn't give; a flattening that isn't above 0; ends out of order; a strokes' image without a reach, or with alpha; a `FormPaint` used in another unit than User, since its form is posed already; a picture of heights without its channel, or laid flat by its `place`; a grain where the paint has no strokes. A mark, lamp or number that isn't finite at an instant paints the base alone; a base or a stop whose colour is no number refuses the frame, as a gradient's does. A lamp with a reach that is grown from a scale of nothing lights nothing there.

## 6. Light on a painted surface

`palladion-architecture-design` found the gap (2026-12-24): the lights' colours above are worked out in the SDK from the shape's one colour, so a gradient, an image or a wash cannot be lit, and an imported drawing's shaded parts stay flat beside lit ones. This is for the landing after the 50th; every field is new, so a package of the 50th stays as it is.

**The meaning.** The surface has a colour of its own at each place: its `base` paint there, or FillColor without one. With `b` that colour in linear light, `Y` its luminance, and `s = min(1, Y / .05)^2`, which leaves what is nearly black without a sheen:

    under all lights     shade (b + shade_sheen s)
    a light `on_base`    strength E^power (b + sheen s)        E the lamp's colour, each channel by itself

both encoded again and held to 1. The light lies over what is there as before, with its stops' alpha times the surface's own: where a gradient or an image has nothing, light has nothing to lie on. The stops of such a light say its alpha alone.

```
FormLamp    + FillColor: E, base white
FormPaint   + base:PaintUse;           // null: FillColor and Opacity are the surface, as they are now
            + shade_sheen:double;      // property Shade, 3 numbers, base white: with these two as they come, today's picture
FormLight   + on_base:bool; strength:double = 1; power:double = 1; sheen:double;
```

- `base` is any paint that a shape may have but a form: a gradient, an image, a blurred picture, a field, by its own unit, so a brush texture at rest bends with the part and is lit.
- **One colour keeps its path and its cost.** Without a `base` the engine works the lights' colours out once a frame on the CPU and the kernel does what it does today. So `set_light` can write `on_base` for every shape: a lamp whose colour changes is then one property on the lamp, where it is now an expression for every stop of every light of every part.
- With a `base` the kernel reads that paint first, with the code it has for it, and then the form with that colour in hand. Added for such a pixel: three decodes, and three encodes a light.
- `P.Palette` stays as it is, with stops of its own colours. Such lights and those `on_base` may be mixed.

## What must be true at the end

First build, sections 1 to 3:

- The CPU and both GPUs agree on every pixel, bit for bit, in the 2D function's battery: capsules, balls, swells and pictures, melted and not, with and without strokes, bent by a net, near and far lamps, rims, added light, seen large and small.
- The height, slope and curvature at a pixel are those of the page's formulas, against a direct evaluation and its differences; the lists by cells change nothing.
- Regression check on the initial probe: the scholar sample, without the shadow of part on part and the dark at contacts, beside `s2_light.py` with the same left out — verifying the general primitives reproduce its light borders within a few pixels.
- A figure of 40 pixels shows no flicker while the lamp moves.
- Measured on the L4: one figure of a quarter of the frame, and the full shot of three near and three far, at 1080p and 4K; frames without forms cost what they do now.

Then the scholar sample itself as a regression check (beside the initial study clip and its ablations), followed by acceptance on unseen drawings and figures across distinct styles and lighting setups that nobody who built this has seen.
