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

**Not known.** What it costs on a GPU beside the edge paint; how it looks with three or more lamp places, and with the lamp off the line between two of them.
