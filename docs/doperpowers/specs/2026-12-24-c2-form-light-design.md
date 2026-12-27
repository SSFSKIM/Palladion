# Light worked out from a form and a lamp (C2, engine half)

Child of `C2`, on `2026-12-24-c2-rest-and-field-paint-design.md` (the place at rest, the field paint, the colour at `t`). Written and built by `light-transport`, 2026-12-24, after `C2-shapes-svg`'s proposal, which `C2-rigs` seconds: the form comes from the pose and not from a baked picture. Read by both, by `palladion-architecture-design` and by an independent reviewer the same day; their changes are in. `C2-shapes-svg` writes the author's side, `C2-rigs` the forms that a rig knows by itself.

## Purpose

The owner judged the first scholar shot as reaching the bar as one reference sample of painterly 2D (2026-12-24: "does reach the bar"). That probe exposed what the engine lacked: general 2.5D form-lighting primitives (`Form`, `FormLamp`, `FormPaint`, `FormLight`) so an author can give any drawing a **form** (balls, tapered capsules, swells, or a height picture, melted together) and drive multi-stop light response, textured edges, and rest-space strokes from moving lamps — while keeping full control over arbitrary palettes, profiles and hand-drawn light shapes. `s2_light.py` of that sample served as the initial calibration probe (the names in brackets are its own), never as a single fixed style or ceiling.

## 1. The form

A form is a list of pieces between **marks**. A mark is a place, a height and a radius (x, y, z, r) in the part's own coordinates, `z` towards the viewer in the same unit; pieces that meet share one, as an upper arm and a forearm share the elbow. The height at a place is what the pieces give, taken in their order:

- **A capsule** between two marks, a ball where both are one or lie over each other (that of the mark whose front, `z + f r`, is nearer to the viewer; of two alike the first), with a flattening `f`. At a place, `c` is the nearest point of the line between the marks across the drawing's plane, `d` the distance to it, and `z` and `r` go straight along the line, rounded into the ends:

      v = z + f sqrt(r^2 - d^2)              up to where that falls with 2.25 f, at d = .91 r
      v = z + f (2.462 r - 2.25 d)           from there on: the same line straight on

  The rounding is a parabola as long as the larger radius (at most half the line) to both sides of an end: with `L` the line's length, `u` the place's way along it from the first mark and `w = min(larger radius, L / 2)`, `z` and `r` are read at 0 up to `u = -w`, at `(u + w)^2 / (4 w)` from there to `w`, at `u` from there on, and likewise from the other end. `d` is to the line itself, whose ends are not rounded. Without it the slope of a tapered or tilted capsule would jump at its ends, and light would step across the elbow. The outer slope (`2.25 f`, first calibrated beside the scholar sample's `2.2`) decides the light on hems and sleeves' corners, so it is part of the meaning; authors shape other surfaces by pictures, swells and stops of their own.
- **Melting** with what came before, `m` the form's width of it (0: the higher one counts):

      h = max(h, v) + max(m - |h - v|, 0)^2 / (4 m)

- **A swell** (a dent where it is negative) adds its mark's `z` times `(1 - d^2 / r^2)^3` within `r` to the height that the pieces before it give. Before the first capsule or picture that is there, there is nothing to swell, and it counts for nothing. Where a form has none of those, it is flat at height 0, facing the viewer, and is lit as that. An eye's hollow in the clip, `exp(-d^2 / r^2)`, is one of 1.9 times the radius.
- **A picture**: a height at rest, one channel of a picture of numbers read as a field's set is (quadratic spline, one cell of margin). It fills (0, 0) to (`width`, `height`) at its `place`, 0 and 1 stand for `low` and `high`, lengths, to which its mark's `z` is added; its slope is that of the height as a function of the place now, so it is turned by the bend where the part has a net. It melts as a capsule does. This is what a hand is (its form is swelled from its outline) and a face with fitted normals. A picture has no edge: outside of itself it goes on as at its margin, so its pieces come first and capsules melt onto it.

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

**Strokes.** One image, read as numbers from its bytes, placed at rest or on the part: red and green are the way from a place to the middle of the stroke that covers it (128 is none, 127 more is `stroke_reach`, along the drawing's axes), blue is the hairs. An image with alpha is refused, since its holes would be numbers too. The normal that the lights read is (1 - `stroke_share`) of the place's own and `stroke_share` of the middle's (.55), as long as that comes out, a rim's `n.z` too: a stroke then has almost one light, and a border runs along strokes. `P`, and so the reach, is the place's own with its own height. Bent with the part's net, the way is turned with it, by the triangle that the place itself lies in, even where the middle lies in another: the middle's place now is the place and the turned way, and its place at rest, where a picture of heights is read, the place at rest and the way. Blue is every light's grain. Seen small, the image's own smoothing takes the way to 0 and the hairs to even, so a far figure is smooth and doesn't flicker. The colour that a stroke carries by itself is a draw of its own over the part, as paper grain is.

**Torn borders.** A painter's border isn't soft: each stroke is on one side of it, in the light or in the shade, and the border is where the strokes change over. `torn` (0 to 1; 0 is all that is said above, to the bit) does that for every border of light on the form alike, the form's own and those of what casts on it. With `s = stroke_share + torn (1 - stroke_share)` in place of `stroke_share`, `w = 1 - .9 torn` and `h` the stroke's blue less a half:

    light       t' = (t + grain h max(1 - 4 t^2, 0)) / w                                    in place of t with its grain
    shadow      v = share taken - 1/2,    v' = (v + torn grain h (1 - 4 v^2)) / w,    taken' = clamp(v' + 1/2, 0, 1)

- So one rule: **a mark reads the light at its own middle, moves its place in the border by a number of its own, and the border is w as wide as it was.** The shift is 0 at the border's two ends, so a torn border fills the width that `softness` gives it and scatters no marks beyond. It wants a mark's number the same over the mark (bristles may vary it a little) and spread over much of -.5 to .5.
- **[binding] A mark flips once.** `t + g (1 - 4 t^2)` goes from -1/2 to 1/2 with one zero between, whatever `g` is, so as a lamp passes, a mark darkens once and brightens once. It lies on the figure, so nothing flickers but what the lamp makes flicker.
- **[binding]** What is meant is the mean over the pixel's places, each by the mark that lies there: its way and its `h` are those of the one pixel of the strokes' picture, not smoothed, so nothing between two marks is a third. The engine comes near that as follows, and the exact renderer (exact-2d) takes the mean itself.
- **[binding] It has no stairs.** A hard edge between marks can't be smoothed by the slope of `t`, since each mark has its own. The strokes' picture is read from a copy with two pixels to the output's, through a cubic B-spline, which over them is as wide as the pixel is, and gives the means of the way, of `h` and of their squares: from these how far the strokes in the pixel are apart, in `h` and in where their middles lie. The border's colours are averaged over that much more, `3 (1 - 4 t^2) grain spread(h)` and `3 slope spread(middle)`, `slope` how much `t` changes over a pixel of the form itself. Smaller copies carry in their alpha how far the blues were apart that they average. Where marks grow smaller than pixels the spread takes the hardness back, and a far figure is as smooth as before.
- **Two strokes in a pixel are told apart.** Between the middles of two strokes may lie something else than at either: a crease of the form, or the other side of a border. Read at the mean of the two ways, the pixels where they meet then showed a light that neither has, and drew a dark line of a pixel round marks that are both lit. So where the middles in a pixel lie apart (`FORM_TWO_APART`), and strokes are larger than a pixel (`FORM_TWO_FAR`), the two of the picture's sixteen nearest pixels that lie the farthest from one another stand for the two strokes, the mean says how much of the pixel each takes, and the light is worked out for both. Measured against the same drawn twenty times as large, that takes between a tenth and nearly half off the error at such borders. It costs the lights a second time in those pixels alone. Where strokes are smaller, the spread serves as before. Soft borders (`torn` 0) are read so too, and a pixel that is nearly all of one stroke is read as of that one, with no width added for the other: else dots of a third light ran along the strokes and flickered.
- **A pixel on the border of what bends** may lie beside every triangle of the net, or on a fold be held by one of another limb. Its place at rest is then that in the last triangle within .75 of a pixel, or in the nearest, measured in pixels; one that has folded over comes last, and rows squashed to less than a pixel are left out (a quarter of one in a net that no light reads). By their shares a large triangle of another limb won, whose light showed as single bright pixels along an elbow. It rests on the order of a net's triangles, a later one over an earlier (`rig/net.py`, `Sheet.over`).
- **How a form leans in the picture goes over a net without steps.** It leans there by how places at rest go by a pixel, which is one number a triangle: where a neck bends into shoulders the light had straight edges along the triangles. A net under a form keeps for each corner the mean of what the triangles about it have, those that go round the same way, and a pixel has the mix of its triangle's three (`NET_SMOOTH`). Its place at rest is what it was.
- What casts and is only partly there (opacity .5) takes as much in its torn shadow as in its smooth one: `share taken` is of what is there, and it is torn as a whole.
- The strokes' picture should have a pixel for each of the output's where the figure is largest; with fewer, marks are as soft as its pixels.

## 3. How it is drawn

A rare paint: record, list of pieces by cells of 16 pixels, and the lights, in the step's paint table. The CPU goes through a cell's pieces in their order with the least and the most that the height can be there: what comes in more than `m` under it is left out, and what comes in more than `m` over it takes all before it out. Both are exact, swells or not. A stroke's reach joins the lists of the cells it can lead to. The kernel goes through its cell's pieces twice, at the place and at the stroke's middle, then through the lights. Expected on the L4: about 100 operations a piece, 5 to 10 pieces a cell, about 60 a light: some 1,500 a pixel with strokes, 0.1 to 0.2 ms for a figure that covers a quarter of a 1080p frame. **Measured** (b0245590e, L4, clocks held): the scholar's frame 150, all parts with their lights and strokes, filling the frame: 0.78 ms for the whole 2D node at 1080p, 0.55 of it colouring, and 1.45 at 4K; six such figures, three near and three far, 2.2 and 3.7 ms. Frames without forms, painted at 4K with images and blurs, lose 0.2 of 4.9 ms in the kernel for rare paints, which now also holds nets, fields and forms (2 to 4 %, three runs in turn).

**A kernel of their own for nets, fields and forms** (c080fd0046). With light on a painted surface (section 6) the shared kernel grew again, and every frame with a rare paint paid for it, images and blurs included. The whole 2D node's colouring on the L4, clocks held, medians in ms, without and with the code for a `base`:

| | without | with | |
|---|---|---|---|
| landscape of images and blurs, 4K | 5.14 | 5.31 | 3.2 % |
| cell of images and blurs, 4K | 6.76 | 6.97 | 3.2 % |
| a large drawing with images, 4K | 2.13 | 2.16 | 1.5 % |
| a figure of one-coloured forms, 1080p / 4K | .748 / .516 | .777 / .538 | 4 % |
| a head on a net under light, 1080p / 4K | .580 / 1.508 | .605 / 1.590 | 4 to 5 % |

So a tile that holds a net, a field, a form, a soft edge or a gradient with a grain or a light of its own (`PAINT_DRAWN`) is in a list of its own, the fourth beside edges, few and many, and has the kernel that knows them; images and blurred pictures keep the smaller one. With soft edges and grain from the 50th in as well (2026-12-25): the landscape is 6.49 ms with one kernel and 5.75 with two, the cell 8.64 and 7.68; one-coloured forms pay 3 to 6 % for sharing theirs with the edges. A tenth of what was left was the arithmetic for colours above white, which the 50th added to every blend: steps that need it are now drawn by the same kernels as these paints, and the two pages take 5.21 and 6.95 ms.

## 4. The shadow of part on part

What stands before a part takes the lamp from it: the beard from the chest, a raised forearm from the sleeve. `cinematic-2d` drew the shot without it (2026-12-24): 1.9 % of the picture changes, on the chest under the beard, the sleeve and the far shoulder; the author of the first remake and `cinematic-2d` both name it among the first things that are missing (2026-12-25). The dark at contacts changed 0.1 % and is dropped. A drawn dark shape on the part (`P.Shadow(atop=True)`) is the soft kind and stays; it darkens every light alike and doesn't follow the lamp.

**The casters' own pieces cast it, in closed form.** Three ways were drawn into the target's own frames (90 and 140, 2026-12-25) beside its march through a picture of the figure's heights:

- *the line to the lamp against the capsules of the other parts' forms*: the beard's shadow on the chest and the forearm's on the sleeve come out as the target's do, to the eye the same shapes;
- *each caster's outline and one plane through it*: the beard's is missing and a false one lies on the shoulder, since a head isn't one plane;
- *a picture of the heights* needs a pass of its own before the frame, made anew whenever the figure moves, and has steps.

So the first. An outline that its pieces don't fill casts a little less than it covers, and that lies under the caster or in the torn edge. (An adversarial read of 2026-12-25 changed what follows: casters with a form of their own, a shadow without jumps, the caster's own coordinates, a property where a number stood.)

A capsule is a row of balls. For a place with its height `P` (section 2), lifted by `lift` towards the viewer, and a lamp at `L`, or along `D` without an end, one ball at `C` with radius `r` gives

    A         the point of the line from P to the lamp that is nearest to C;  d = |A - C|
    share     clamp((r - d) / w + 1/2, 0, 1) x clamp(2 r / w, 0, 1) x clamp(|A - P| / w0, 0, 1)    w0: softness, at least a pixel; w = w0 + spread |A - P| across the drawing's plane
    way       from P to where the line meets the ball, across the drawing's plane: to A, less the part of sqrt(max(r^2 - d^2, 0)) that lies in it
    free      clamp((|L - C|^2 / r^2 - 1) / 8, 0, 1)                                                  1 for a far lamp
    shadow    free x share x clamp((reach - way) / (.6 reach), 0, 1)                                 without the last for a reach of 0

and a capsule the most of three: the balls at its two marks, and the one at the point of its axis that is nearest to the line. That times the caster's own opacity is what it takes of what the other capsules leave: with the most of them instead, a notch lies in the shadow of one limb wherever two of its capsules meet, which a flat style shows.

- **[binding] It has no jumps**, as the place, the lamp or the marks move, or a radius grows from nothing. That is why the balls at the marks count too: where a limb turns through the way to the lamp, the nearest point of its axis leaps from one end to the other. And why the share goes to 0 with `|A - P|`: where two parts meet, a place lies in the other's body, and the shadow there has to begin at nothing.
- `spread` makes an edge softer the farther it lies from what throws it, as a flame's size does: crisp where an arm lies on the coat, soft at the far end, where the balls of one arm would else show as fingers.
- What the lamp is about to touch lets it by (`free`), and by itself: the hand that holds a flame would else darken the whole man, since every line to the lamp ends in it. It is asked of each ball, so the elbow of the same arm goes on casting. (It takes the place of `shadowed` going down as an arm reaches, which an author would have had to think of.)
- **[binding] The line is taken into the caster's own coordinates**, its heights divided by the capsule's flattening, since its bodies are round there: exact for a caster or a part that is squashed or turned by its scale. `w` goes across by sqrt |A|; `way` is measured in the part's drawing.
- **[binding]** Lengths are the form's, as its marks' radii are, not pixels, so 1080p and 4K show the same shadow, each edge smoothed at its own size.
- A light keeps `1 - shadowed x shadow` of its share. `shadowed` is a property of the light, base 0: the lamp's three lights are taken, the moon's is not.
- With strokes the shadow is read `stroke_share` of the way to the stroke's middle, its height taken straight between the two that are known: one number says for every border how far a stroke decides as a whole. At 1 a stroke lies on one side of a border or on the other. `torn` (section 2) makes that edge a hard one.
- Pictures of height and swells cast nothing.

```
FormPaint   + casters:[FormCaster];
            + shadow_reach:double; shadow_softness:double; shadow_lift:double; shadow_spread:double;     // lengths of the form's space, so not the lamp's; a reach of 0 has no end
FormCaster    node:uint;                    // a node of 2D: where the caster lies, and how much of it there is
              form:uint = none;             // the Form that casts, in that node's coordinates; without one, that of the node's paint as it is now drawn
              raise:double;                 // how far it stands over this part's plane, added to its marks, in the part's units
              lies:bool;                    // its marks' heights count from what is under them, wherever they go
FormPaint   + ground:uint = none;           // what such a caster lies on, where that is more than the part itself: the whole coat for a fold of it
FormLight   + property LightShadowed: 0 to 1, base 0
```

- `raise` is there because parts whose forms are swelled from their outlines all stand on height 0: a forearm over the chest would lie inside it and cast nothing. A rig that gives its marks real heights leaves it at 0.
- A height that is said once is right where the caster was drawn. A forearm that is raised from the hip to the chest stands on another height at each place, .4 of the chest's width higher in its middle than at its rim, and a shadow comes off a limb that stands more than about its own radius too high. So one that `lies` is measured where it is: the height of the form under each mark (at rest, on a drawing that bends), and for a capsule as much more at both ends as the form stands over the line between them, for a limb is as stiff as a rod. What it is measured by need not be fine: pictures of heights are read straight between their cells, and pieces are not melted.
- A caster that can't reach the part's box is left out of what is written for the frame: a figure has some twenty, a fold of the coat meets one or two.
- A `form` of its own lets a hand that is lit by a picture cast with three capsules, a detailed head with four, a staff without light of its own at all, and an arm that shares one melted form with the chest throw its shadow on it.
- A caster counts as far as it is there: the opacities and layer fades of its ancestors that the part doesn't share, as a SoftPicture's source has it. One that is hidden, without area or not finite casts nothing, and leaves the light alone. A mask or a clip on it cuts nothing from its shadow. A drawing switched by a Choice casts with the paint that it has now.
- Nothing shades itself: for each user of the paint, a caster is passed over that is the user, or that casts with the Form that the user is lit by.
- A caster may lie in another layer, by the lamp's rules.
- A lamp at the place itself, or a far one without a direction, gives no shadow.

Cells of 16 pixels list the capsules that can reach them: the line from the cell towards the lamp, as long as the reach, against the axis across the plane. Each lamp has cells of its own, and its lights share what was worked out for the first of them.

Built (2026-12-25), measured on the L4, clocks held, the whole 2D node's colouring in ms, 1080p / 4K; "shaded": before each lit part a limb of three capsules, a third of its size over it, that shades every light, far more than a shot has:

| | before | no casters | shaded |
|---|---|---|---|
| a figure of one-coloured forms | .713 / .565 | .745 / .587 | .940 / .793 |
| a head on a net under light | .656 / 1.770 | .673 / 1.825 | .904 / 2.427 |

A form without casters pays 3 to 4 % for the code beside it; half of that is there with an empty function in its place. A kernel of its own for shaded forms would save it, and cost two pipelines more: not worth it at .02 to .06 ms. Asked to be a call and not laid into the light's loop, the function makes every form 70 % dearer.

Must be true at the end, beside what section 3's build had to show: the scholar's frames 20, 90 and 140 with `C2-rigs`' forms beside the target's; an elbow of two parts, a limb turning through the way to the lamp, a tapered one too, a piece growing from nothing and a caster fading out, each followed over frames without a step; a figure of 40 pixels without flicker; frames without casters cost at most 5 % more.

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
  stroke_reach:double; stroke_share:double; torn:double;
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

Refused at load, by node: a form without pieces, or a mark that `values` doesn't give; a flattening that isn't above 0; ends out of order; a strokes' image without a reach, or with alpha; a `FormPaint` used in another unit than User, since its form is posed already; a picture of heights without its channel, or laid flat by its `place`; a grain where the paint has no strokes. A mark, lamp or number that isn't finite at an instant paints the surface as no light reaches it; a base or a stop whose colour is no number refuses the frame, as a gradient's does. A lamp with a reach that is grown from a scale of nothing lights nothing there.

## 6. Light on a painted surface

`palladion-architecture-design` found the gap (2026-12-24): the lights' colours above are worked out in the SDK from the shape's one colour, so a gradient, an image or a wash cannot be lit, and an imported drawing's shaded parts stay flat beside lit ones. This is for the landing after the 50th; every field is new, so a package of the 50th stays as it is.

**The meaning.** The surface has a colour of its own at each place: its `base` paint there, or FillColor without one. With `b` that colour in linear light, `Y` its luminance, and `s = min(1, Y / .05)^2`, which leaves what is nearly black without a sheen:

    under all lights     shade (b + shade_sheen s)
    a light `on_base`    strength E^power (b + sheen s)        E the lamp's colour, each channel by itself

both encoded again and held to 1. Such a light lies on what is there only as far as that covers, and leaves its alpha: where a gradient or an image has nothing, light has nothing to lie on. Its stops say its alpha alone.

```
FormLamp    + FillColor: E, base white
FormPaint   + base:PaintUse;           // null: FillColor and Opacity are the surface, as they are now
            + shade_sheen:double;      // property Shade, 3 numbers, base white: with these two as they come, today's picture
FormLight   + on_base:bool; strength:double = 1; power:double = 1; sheen:double;
```

- `base` is a gradient, an image or a field, by its own unit, so a brush texture at rest bends with the part and is lit; at rest only where the form's paint is too. A blurred picture can follow; until then it is refused by name.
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

For section 6: a frame of forms with one colour each costs the same with the code for a `base` in the kernel as without it. If it doesn't, forms with a base get a kernel of their own. **Measured: 4 % more** (the table in section 3). They share it for now: a fifth kind of tile costs two more pipelines and a bit of every tile's head, for 0.03 to 0.08 ms in a frame of forms. It is worth taking up again once frames are full of them.

Then the scholar sample itself as a regression check (beside the initial study clip and its ablations), followed by acceptance on unseen drawings and figures across distinct styles and lighting setups that nobody who built this has seen.
