# What stands between two drawings of light (C2, 2026-12-24)

**Question.** A figure is drawn once, and its light twice or more: the lamp on the table, the lamp beside the face. The lamp moves in between. The two sets of light shapes come from two pictures, so they share no curves, and one has islands where the other has none. What does a frame between them show?

**Tried** in numpy (`perf/tools/rigs/light_fields.py`) on a drawing nobody tunes a target to: the boy's portrait, repainted twice by the image model under one small lamp ($0.09 for both). It kept the drawing where it was and changed only the light. Each part (skin, tunic, hair) has its own light, continued past the part's edge and cut by the part.

| In between by | What one sees |
|---|---|
| Cross-fade of the two | Both light shapes at once, half as strong: a double exposure |
| **Mixing how far each place is from the light's edge** (a distance field a picture; the light is where the mix is above 0) | One light with one clean edge that travels over the face; islands under the eyes grow and join; the nose's shadow comes out by itself. It reads as the lamp being lifted |
| The same, the step at 0 as wide as a map says | Hard at the nose, soft on the cheek, at no further cost |

The film with the first and the third side by side: `~/.local/share/palladion-rigs/light/lamp-lifted.mp4`; six moments of all three: `rows.png` beside it. Judged by me, from still frames.

**What follows.**
- Light shapes for a few places of the lamp need no matching curves and no in-between drawings. They are pictures of one number a pixel, `sum over lamp places of w_k(lamp) d_k(p)`, and a paint draws `step(that / softness(p))`. Four lamp places are the four channels of one picture; a pixel reads one or two texels.
- A distance changes slowly, so the picture may be coarser than the frame and its edge stays sharp, as with letters drawn from distance fields. How coarse is not measured; a corner gets rounder with it.
- It bends with its part by the place at rest, which `light-transport` builds for every paint.
- For a part whose light is one simple shape, an outline (the ellipse on a head, the band on a limb) stays the better form: sharp at any size, and the lamp may stand anywhere.
- It does the edge paint's soft and hard edge for light shapes, though not its place along the edge, which washes and drawn lines need.

## The same day: how the numbers are made

Two more paintings, so that the lamp stands at four places on a way over the boy (from below, before his chest, beside his face, above on the other side; $0.09). The making of the numbers is now `python/palladion/rig/light.py`, and `perf/tools/rigs/light_fields.py` uses it. The film of the way: `~/.local/share/palladion-rigs/light/four-lamps.mp4`, fifteen moments of it in `four-lamps.png`.

| Tried | Seen |
|---|---|
| A distance as it is (a transform of the painting's pixels) | Its creases show in a mix: corners and hairs on the border, most where two lights lie on opposite sides. A light narrower than its softness gets a bright ridge and mitred corners |
| The distance blurred, wider the farther off | Rounder. Hairs stay where the slopes nearly cancel. The ridge goes, but one place no longer shows the blurred light: off by up to .5 of full |
| **The light's own blur read back as a distance**: `-g · N⁻¹(share)`, N the Gaussian's distribution, `g` the window's deviation, .27 of the softness near the border and growing with the distance beyond it | One place shows exactly the drawn light under its blur (within .02, softness 8 to 90 pixels, a bar 11 pixels wide). A straight border's distance is right within .06 pixel up to 6 pixels off, .2 up to 25. The mixes are smooth |
| The step as wide as the softness, whatever the mix | A hard border gets blurred where the two slopes partly cancel |
| The step divided by the mix's slope | Hard again, but a soft thin light at a painted place gets its ridge back |
| **The step divided by the share of the parts' slopes that the mix keeps** | Hard where drawn hard, and a painted place is untouched |

**How coarse.** The numbers kept as coefficients of quadratic B-splines (nine reads a pixel), fitted by least squares. The border's error in pixels of the 1536 x 864 drawing, on the face: every 4 pixels .01 mean and 1.0 at most, every 6 pixels .03 and 1.2, every 8 pixels .05 and 1.8, every 12 pixels .13 and 3.1. At 8 the tips of the nose's shadow round a little, at 12 visibly. Picking every 4th value in place of the fit gives a border that ripples. So 6 is the usual.

**How many paintings.** From below straight to beside the face, the mix invents lights round both eyes that meet; the painting made for the place between shows one slanting border instead. Both read as light, only the second is drawn as an animator would. Between places some 40 degrees apart the mix looks drawn. From the right side to the left (the last leg) a patch on the neck goes ragged for some three frames: that leg wants one more painting.

**One channel for a whole way** (at each pixel the lamp's position at which it turns light) was thought through and not made. It holds a pixel that turns once. Here the lids and the skin under the eye are lit, dark and lit again. As the paint reads only the two to four places that count, the saving would be memory alone, 40 to 160 KB a place.

## A part nobody painted under a lamp

The same paint lights a part by its form. The drawn region is blown up like a cushion (a Poisson equation over it, and the root of twice its solution, which makes a long strip half a round bar), with its ink lines as creases; a head takes its rounded `Form`. The three channels are the normals, the weights the lamp's direction in the part's own frame, the offset where light turns to shade. `relief` and `toward` in `rig/light.py`; `FieldPaint.keeps_width` is false for it, since the slopes of normals cancel by nature.

Tried on the boy with the same four lamps (`~/.local/share/palladion-rigs/light/form.png`): hair, neck and cloth read as lit from the right side, also from overhead and from behind him, where nobody painted anything. It throws no shadow of the nose, the chin or the hair, and its shapes are rounder and less chosen than the painted ones. So paintings for faces and for what a shot looks at, the form for limbs and cloth that move.

**Not known.** What it costs on a GPU beside the edge paint; how it looks when the lamp may go anywhere and not along one way. Judged by me from still frames of the film.
