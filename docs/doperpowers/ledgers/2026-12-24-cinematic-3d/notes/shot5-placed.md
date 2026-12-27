# Shot 5 again, on the head for the 52nd: strokes that are copies, lit at their own place

Head: `c12/n6-light-at-place` dfd562e588 (2026-12-26), then 66f1d2f7f1, which mended point 1 below the same day. Scene `src/shot5_placed.py`, painter `src/shot5_placed.slang`, rows `src/shot5_placed_rows.py`. The first time: `shot5-engine.md`, version e.

**What is gone:** every colour and every light worked out beforehand (the target's C++ for 14,000 strokes and 168 frames; 24 rays at each vertex), the look undone by hand, the packing of numbers for strokes, 600,000 triangles of lanes. A stroke is a card with one of 24 pictures; its row says where it floats, what it lies on, how thick and how dense its paint is; its material asks the scene's lamp at the stroke's place on the bay.

| | Strokes | Lit |
|---|---|---|
| land, village, far hills | 13,674 | at their place, by the engine's lamp with its shadow |
| leaves, flowers, ship and sails | 1,101, moving | at a place that goes with the leaf's triangle and the sail's (u, v) |
| sky | 2,396 | the sky's own colour at the stroke's middle |
| water | 1,828 | the mirror read beside its own direction (still four pictures drawn before) |

**Look at:** `clips/shot5-placed-f.mp4`; `frames/shot5_placed/tf3.jpg` (target left, engine right, frames 48, 80, 124); **`clips/shot5-placed-g-lamp-moves.mp4`**: one word more (`SWING=240`), the lamp goes 240 m to the left and back, and the whole painting is painted anew, stroke by stroke, each changing as a whole (`g-step.jpg`, six frames in a row).

**How near.** Of e's five differences, 1 (cut strokes) and 2 (leaves bluer) are gone; the sky, the leaves in front and the ship's mirror are nearer to the target than e. Left: glints and wake a little sharp (still plain triangles), far palms stand still, the dark patch before the near stones (it isn't a mirror image in the target either).

## What stopped me
1. A material on copies is tried by the build with 0 in every field of its row. `normalize(p.face)`, or a normal by the row in `place`, is refused at a line that is right. Smallest scene: `engine-repro/shot5-placed/row0.py`. **Mended**: it is tried with rows of the table.
2. In which space a normal by the row is, where a card has a size of three numbers: turned back into the card's axes and **multiplied** by the size (a point is divided). Now in the guide.
3. "Seen from behind, the engine turns the normal over": a card has to show the eye its front, or light and shade change sides. Now in the guide.
4. A place that stands still under a leaf that bends lay up to 13 cm (one in ten: more) beside it, and single strokes went nearly black in full light. A larger `clear` moved the fault to other strokes. Right was the place on the leaf's own triangle at each pose, and on the sail by its own formula.
5. A stroke that must keep to its own thing (a wall, a sail): a mask of 64 x 16 for each of 1,416 strokes in one picture, by whose each pixel is. A mark can't ask what lies behind it.

## The way round what is still missing
- The mirror is four pictures of the bay drawn before and a walk through their depth.
- `eval` can't read the place's own position in the scene, so the row brings it a second time.

6. **With the shutter's 8 steps, which a master has by itself, the bay isn't drawn on an L4:** `a frame of 19479505408 bytes is larger than the frame budget could ever hold`. 4 steps are drawn, 6 are refused (14.4 GB), 8 without the strokes are drawn: 2.5 GB for each step, all of it see-through strokes. Told to `C12-package-shaders`.

## Milliseconds
L4, 1080p, shutter closed, `palladion master` over 168 frames, others on the card: **54 a frame, 14 without the strokes**. A first picture after a change of the shader: 4.4 s. Three of eight starts of the daemon took 109 to 154 s until its pipelines were there, one of them with nothing changed since the start before; why isn't known.

## How to run it
`s5eng_data.sh` (meshes, once), `ROWS=1 s5f_build.sh f` (rows and package, on a build machine), `s5f_gpu.sh f film` or `s5f_gpu.sh f still 124` (an L4), `s5f_cpu.sh f 124` (processors, 1 to 3 minutes a picture). `s5f_build.sh g SWING=240` moves the lamp, `BAKED=1` takes the numbers baked before.
