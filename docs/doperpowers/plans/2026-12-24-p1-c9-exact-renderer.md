# The exact renderer: whole scenes, 2D and 3D

> Leaf plan of `C9` ([Phase 1 spec](../specs/2026-12-05-phase1-studio-visual-core.md), "The exact renderer"). What binds it is root `I4`, reference strategy 9 (the owner, 2026-12-24). Led by `C9-reference-hardening`. Status: started 2026-12-24.

## What it is for

A change to the engine is right when its picture is the picture the scene and the documents define. Until now that could be shown for flat shapes, for closed forms and for a few hand-made references. This renderer draws the defined picture itself, slowly, for any frame of any package, says how far off it may still be, and gives the size of each approximation the engine makes. What it cannot draw it refuses by name, and that kind of visual is unproven until it can.

## The four questions

**1. Where the values come from.** From the package and from `cpp/eval` at any instant: `SceneEvaluator::evaluate(flicks)`, which gives every node's transform, properties, opacity, paths and gradients in binary64, before anything is realized for a view. The renderer links `pld_ir` and `pld_eval`. It takes nothing from `cpp/scene`, `cpp/render`, `cpp/rhi`, `cpp/gpu` or `shaders`, and not the `FrameSnapshot` or a frame's description, which are part of what is judged. `pld_eval` links `cpp/curve`, whose flattening and stroking the engine draws with: the renderer includes none of its headers and expands strokes itself. A test reads the link line and the includes and fails on any of these.
- *A formula surface is the formula.* It is met as triangles whose corners and normals come from the formula itself in binary64, cut until the surface departs from them by less than 0.02 pixel. The package's `u_samples` by `v_samples` is how finely the engine draws it, an approximation. A switch draws that grid instead, so that a difference can be put down to it.
- A mesh is its triangles, with its normals mixed between corners.
- *Not everything drawn is in `evaluate()`.* These it takes from elsewhere:

| | From |
|---|---|
| Paint order, clips and masks, isolation, blend modes, joins, caps, fill rules; an automatic colour range (`Baked.color_ranges`); a trail's points | the package |
| An automatic fill's colour, the sum of several environments | computed here, by the light's definition page |
| The drawn lines of a `LatticeLines` | computed here from the schema's definition; refused by name until then. `evaluate()` gives another path for it, the one that reads are taken on |
| A traced curve | the evaluator's chords, within 2^-16 of the frame's height (0.016 pixel at 1080 lines), a bound that is stated and that drawing again cannot halve |

**2. What a pixel is.** The square of the pixel, evenly weighted, and `I4`'s resolve with the number of samples and of shutter steps let go to infinity. Light is averaged over the shutter and the lens, and the picture over the square: at each place of it, `O`, `W`, `S` and the cover of the light are that place's own means over one class of instants and over the lens, `I4`'s "The picture at a place of the pixel" makes a colour of them, look included, and the pixel is the mean of these colours in the working space, weighted under an overlay by what it leaves open at each place. (Changed with `I4` on 2026-12-25. Before, light was averaged over the square too and went through the look once; so do engines up to the 50th, and they alone are judged by pictures of that rule. A record says `look_at`: `place`, or `pixel` for the old rule, and `compare.py` refuses a mix.) The overlay itself is the mean over the square of the exact composite, in sRGB-encoded values. Every surface is shaded at every point that a ray meets. 
- *Over the shutter* every value of the scene is taken at its instant: the camera, places, shapes, lamps, materials and opacities alike, and lamp, receiver, blocker and camera at the same one. An interval of positive length on which everything that the overlay shows at a pixel keeps the same evaluated values is one class. At every other instant the class is that instant, tone-mapped by itself. A frame without blur, or of one step, is its opening instant.
- The engine holds the background, the exposure, materials and a card's drawings as they are at the opening. That is an approximation: a white unlit surface that fades in over a second is off by up to 3.5 codes. A switch holds them here too, so that its part of a difference is known. The verdicts are taken with that switch on, against the same approximation, and its size is stated once beside them; it is a fault only where such a value jumps within a frame or drives something that also moves.

The result is kept in the working space as floats; 8-bit codes are made from it to compare.
- The engine's four samples, its one shading for each surface in a pixel, its table for a lobe, its shared rays, its key views and its two views for a shutter are approximations. This renderer gives their size. That a number is not zero is no fault.
- The size of the picture is part of the question, since some of these depend on it. The engine is asked for the same size.

**3. How it states its error.** The samples of a pixel fall into 16 independent batches, each a randomised low-discrepancy set. The final code is made from all of them, and its standard error from leaving out one batch at a time, through the tone map and the encoding, so that it is an error of the final 8-bit picture, for each pixel and channel. A pixel takes more samples while its own error or a neighbour's is over a quarter of the tolerance: 0.25 code, unless a run states another. A pixel still above it when its budget ends is marked and takes no part in a verdict.
- *The number is not chosen by the samples that are kept.* A first round sets how many a pixel needs, and is thrown away. No pixel has fewer than 256, and lamps and the mirrored lobe are both sampled, since batches that all miss a thin wire or a glint agree on the wrong value.
- *Before a difference is reported* its pixels are drawn again with another seed and four times the samples.
- *What is left out is told.* Every table gives the share of pixels above their error and a picture of where they lie. They count as unproven, and with more than 1% of the picture's pixels among them no verdict is given.
- Where a class is a single instant, a mean of tone-mapped values is wrong by an amount that no spread between batches shows. There the rays for each instant are doubled until the picture stops moving, and the last change is stated beside the standard error.
- Light at a place is itself an integral over lamps, sky, the mirrored lobe, time and lens, and a look of a noisy mean is wrong on average. So a place has inner points of its own, that error is taken off or shown to be small by doubling them, and what is left is stated beside the standard error.
- What more samples do not reduce (the triangles of a formula, the chords of a curve, the steps of an integral) is found by drawing again with half the step, and is stated beside it.
- The stated error is itself checked: on the closed forms, and between two runs with other seeds, the differences must spread as the stated error says.

**4. The outside path tracer: pbrt-v4**, built in binary64. Its rough metal is GGX with the height-correlated Smith term, as ours is; Mitsuba's is the uncorrelated one. It gets the same triangles, grey materials and direct light alone, and judges what both define: what is seen and shadowed, a rectangle lamp, a sky, a sun with a width, one bounce off a rough metal and off a matte surface. The comparison is made once for each of these and again when that part changes. It is no job of the gate. What pbrt cannot check (the bounces between slopes, the share of the matte part, the fill, bent normals) are choices of ours, marked so on the definition page: for these, agreement shows that the engine draws the choice, and energy is their own check.

## Parts, and who builds them

No author has built any part of the engine's renderer. The authors read this plan, the definition pages ([light](../specs/2026-12-24-3d-light-definition.md); 2D's follows before its first verdict) and the other documents, never `shaders/`, `cpp/render/`, `cpp/scene/` or `cpp/curve/`; where a definition is missing they ask `C9`, who asks its owner, and the text is mended first. What was read in the engine to write the definitions below was read by `C9` and confirmed by the owner of each.

| | Part | Who |
|---|---|---|
| Lead | The definitions; the comparison with the engine and its tables; pbrt; the first set; the store of finished pictures | `C9-reference-hardening` |
| 3D | `tests/reference/scene/`: rays, surfaces, lamps, the pixel and its error, looks; then see-through surfaces; cards and text in the world; the shutter; the lens | `exact-3d`, a new session |
| 2D | `tests/reference/paint/`: strokes, gradients, groups, clips, masks, blend modes, soft effects and images, by exact area; then layers in the world and the drawn-light look | `exact-2d`, a new session |

The two parts meet in one interface, which the 2D part offers and the 3D part calls: for an overlay at an instant, its premultiplied encoded colour and alpha over a pixel's square, and its alpha at a point of it; the intervals of the shutter on which these are constant; and for a drawing on a card, whose shapes mix as flat ones do, its premultiplied encoded colour and alpha at a point of the card's plane. Until it is there, a frame with both is refused. A layer in the world is another interface, a finished picture after its shutter and lens, since `I4` spreads a layer before it is laid on what is behind it.

One program, `pld-exact-frame <package> --frame N --size WxH [--shutter STEPS|exact --angle A] [--look NAME] --out DIR`, writes the picture, its error and a record of what was asked, by which version, at what cost.

**Order in 3D** (by what waits for a judge):
1. Opaque meshes and formula surfaces with every kind of lamp, the sun, the sky and the fill, and their shadows.
2. See-through surfaces in their true order.
3. Cards and text in the world with their own drawings, and labels over the 3D view.
4. The shutter by many instants, with overlays held to their instant and place in the pixel as `I4` says; then the lens.

**Order in 2D:** strokes, gradients and blend modes; groups, clips and masks; blurred pictures and images; layers in the world.

A later kind of visual (textures, holes cut by an image, package shaders, many local lamps, lines on a surface) lands with its part here.

## Pictures and tables

- *Which frames.* Three of each scene, at fractions of its length taken from the SHA-256 of the scene's name, so that nobody chooses them. The first set is the thirteen shots of `perf/c11/unseen/1` and the 3D scenes of `examples/`.
- *How large.* 480 by 270 for light and see-through layers, 1920 by 1080 where edges and text are the question.
- *Kept once.* A picture is named by the hash of its package, frame, size, shutter, look, error and the renderer's version, which rises with any change of a definition. The files stay on the build machine; the record (names, errors, times) is in the repository.
- *The table,* for each scene and kind of visual: the engine's mean, RMS, 99.9th percentile and largest difference in codes and in OKLab, over the pixels whose own error is small enough, and a picture of where they are. Differences go to `palladion-e4` and to the lead who owns that visual, with a copy to the advisor.
- *Cost.* Processors alone, on `palladion-cpu`. A pixel needs from a hundred to some ten thousand rays; at an estimated million rays a second for each core, a quarter-size frame takes from seconds to a few minutes.

## Accepted when

1. On the closed forms (a furnace, whose total is the page's own `E B + 1 - E` for white, lit sphere, a rectangle over a floor, a half plane's penumbra under a sun with a width, a tilted plane under the sky, a stack of glass, an edge under an overlay) it is within its stated error, and that error is honest by the test of question 3.
2. pbrt agrees with it on what both define, within both errors.
3. Each part comes with its list of what is covered, its error on the first set, and the table of the engine against it.
4. It refuses by name everything else, with a test for each kind of node, field and value that a package can hold and it does not draw.

## Progress

- [x] (2026-12-24) The design, read once by an independent reviewer: nine findings, all taken into the text (what a class is over the shutter, values held at the opening, errors that the batches cannot show, what `evaluate()` does not give, `plus` and cards at the interface, the fill and normals in the light's definition, what pbrt cannot check, a definition page for 2D). `3d-light` confirmed the light's page and corrected four lines.
- [x] (2026-12-24) pbrt-v4 (b606ad993) built in binary64 on `palladion-cpu`.
- [x] (2026-12-24) Opaque lit scenes draw (`exact-3d`): sun, panel, sky and fill with their shadows, every closed form within the stated error. `gearbox` and `diorama` 300 also with glass and water in their true order, at 480 by 270 in two to four minutes on 32 threads; 0.02% and 0.2% of their pixels are over 0.25 code.
- [x] (2026-12-24) **pbrt agrees with it** (`tests/reference/standard/pbrt_check.py`): a floor, two boxes, a leaning plate and a thin post, 240 by 136, direct light, one bounce. Both sides carry 0.2 to 0.4% error a pixel; "apart" is in units of both errors together, and 0.27 to 0.5% beyond three is what chance gives. The whole light's error is nearly all that of the scale between the two, one number for each kind of light, taken from pbrt's picture of a thing whose light is known. The sky's 0.02 to 0.03%, two to three of those errors, is most likely pbrt's, whose sky is an image of 2048 by 2048.

  | Light and surface | Whole light, ours against pbrt | Pixels over 3 errors apart | Over 6 | Largest |
  |---|---|---|---|---|
  | Panel, matte | −0.009% ± 0.010% | 0.41% | 0.004% | 7.1 |
  | Panel, rough metal | +0.000% ± 0.011% | 0.30% | 0.005% | 7.5 |
  | Panel of two sides, matte | −0.009% ± 0.010% | 0.42% | 0.004% | 7.1 |
  | Panel of two sides, rough metal | −0.001% ± 0.011% | 0.30% | 0.006% | 7.5 |
  | Sky, matte | +0.019% ± 0.009% | 0.59% | 0.004% | 8.5 |
  | Sky, rough metal | +0.030% ± 0.010% | 1.03% | 0.010% | 9.1 |
  | Sun 0.25 rad wide, matte | −0.007% ± 0.009% | 0.42% | 0.005% | 8.0 |
  | Sun 0.25 rad wide, rough metal | +0.002% ± 0.009% | 0.42% | 0.003% | 6.8 |
  | Sun 0.0093 rad wide, matte | −0.007% ± 0.009% | 0.40% | 0.004% | 8.2 |
  | Sun 0.0093 rad wide, rough metal | +0.003% ± 0.009% | 0.37% | 0.003% | 7.2 |
- [x] (2026-12-24) The first set: 19 scenes, three frames each by the hash of the scene's name, all 114 engine pictures (two sizes) drawn by the frame loop on Mesa's CPU driver from the 48th's tree.
- [x] (2026-12-24) `exact-3d`'s stated error holds between two seeds on a whole frame (`gearbox` 300: the difference over the stated error has a standard deviation of 1.038 where 1.035 is due).
- [x] (2026-12-24) **Flat frames draw (`exact-2d`), and the engine agrees with them.** Fills, strokes, gradients, groups, clips, masks and blend modes, by exact area; a 1080p frame takes about a quarter of a second. The 48th's frame loop against it, frames chosen by the hash, in 8-bit codes, the engine's rounding included:

  | Scene and frames | Width | Largest mean of a channel | RMS | RMS where nothing changes | RMS at edges | 99.9% of pixels within | Largest | Pixels over 1 code |
  |---|---|---|---|---|---|---|---|---|
  | accumulation 954, 2635, 2701 | 1920 | 0.01 | 0.11 to 0.19 | 0.13 | 0.49 | 2.5 | 14 | 0.31% |
  | foundation_seams 267, 1215 | 1920 | 0.00 | 0.10 to 0.12 | 0.00 | 0.78 | 2.1 | 14 | 0.18% |
  | fourier 550, 3008, 3046 | 1920 | 0.02 | 0.10 to 0.17 | 0.08 | 0.69 | 3.0 | 12 | 0.43% |
  | ivt 279, 297, 1011 | 1920 | 0.00 | 0.08 to 0.15 | 0.01 | 0.40 | 2.7 | 11 | 0.45% |
  | orbits 797, 1655, 1842 | 1920 | 0.05 | 0.26 to 0.29 | 0.26 | 0.46 | 2.2 | 12 | 0.33% |
  | rotation 396, 2456, 2637 | 1920 | 0.01 | 0.14 to 0.16 | 0.07 | 0.62 | 2.8 | 14 | 0.35% |
  | vector_spaces 40, 552, 769 | 1920 | 0.00 | 0.04 to 0.10 | 0.05 | 0.45 | 1.2 | 9 | 0.12% |
  | all of them | 480 | 0.05 | 0.09 to 0.50 | 0.27 | 1.22 | 7.6 | 21 | 0.6 to 5.6% |

  What is left is at edges, single pixels by up to 5% of cover. The one thing that differed was the definition's: a line that has only begun to grow (`rotation` 396) drew a dot in the exact picture, and the 2D page now says when a path has no length (drawn again, it is in the table). No fault of the engine's was found in these frames. None of them has a gradient, a group or a mask; frames that do come next.
- [x] (2026-12-24) `exact-3d` as a whole reviewed by one reader (no wrong term in the light; seven defects at the edges of moving and formula surfaces, mended) ; frozen at 25c83c0e1 with overlays, cards and images on surfaces in it (their own review: three faults, mended), which waits for the lamps' light to land; the 12 lit frames of `classroom`, `gearbox` and `diorama` are drawn. `exact-2d` reviewed up to its groups and masks (seven defects, mended); lattices and blurred pictures are at a second reader. The comparison reviewed: what a record says of its largest change at half a step no longer excuses a pixel.
- [x] (2026-12-24) The paints' set: `C2`'s six scenes (gradients, shadows, glows, blurs, layers, inner shadows, images, an imported drawing), the design's three target frames and `examples/print`, each drawn by the loop from `c2/picture-paint` 38e08ba1b.
- [x] (2026-12-24) **Unlit and evenly lit 3D: the engine is right but for its four sample places.** 480 by 270, one shutter step, RMS in codes against the exact pixel. "Places" are the exact renderer's own light at that many points of the pixel, so only edges differ. The engine's edges show no shift and no blur.

  | Frame | Engine (48th), where nothing changes | Engine, at edges | 4 places | 8 | 16 | 64 |
  |---|---|---|---|---|---|---|
  | cats 611 | 0.15 | 6.1 | 6.2 | 4.0 | 3.2 | 1.1 |
  | cats 385 | 0.21 | 3.3 | 3.7 | 2.3 | 1.7 | 0.6 |
  | kirchhoff 2515 | 0.07 | 4.0 | 4.0 | 2.7 | 1.9 | 0.7 |
  | kirchhoff 294 | 0.00 | 5.3 | 5.8 | 3.2 | 2.4 | 0.9 |
  | kirchhoff 2515, 1920 by 1080 | 0.09 | 3.2 | 3.3 | 2.3 | 1.7 | 0.7 |
- [x] (2026-12-24) **Under lamps, first look** (`c5/surface-light` 86ed31611 on the L4). The sun, its shadows and lit colours agree within a code. The sky's light does not yet: metal mirrors sky that is blocked (`gearbox`'s brass gear 56, 43, 21 codes too light), a matte floor in shadow is 7 codes too light, `classroom`'s dark walls are blotchy by 4 to 5 codes RMS about the right mean. Each is with a builder of `3d-light`; the floor's was hidden from their own check, which shared the code. RMS over the frame: `diorama` 3.5 to 3.7 (1.3 where nothing changes), `classroom` 5.3 to 6.2, `gearbox` 11 to 12.
- [x] (2026-12-24) **Images on lit surfaces** (`c5/image-scenes` c0b2225dc): RMS 0.5 to 0.8 code where nothing blocks a light, colour, repeat, turning and filtering at a grazing angle included. That branch draws no shadows, so the rest of the two scenes waits for the head that does.
- [x] (2026-12-24) `exact-2d`'s lattices and blurred pictures reviewed (six findings, mended), frozen at 5fa0cf321.
- [x] (2026-12-24) **Paints in 2D** (`c2/picture-paint` 38e08ba1b, 480 by 270, in codes): right in every kind, with one fault. An inner shadow counts its shape's cover twice and so draws a dark line of a pixel round the shape, up to 36 codes; it is with `C2`. Images drawn much smaller and blurs under 1.25 pixels differ on purpose.

  | Scene | Largest mean of a channel | RMS where nothing changes | RMS at edges | 99.9% of pixels within | Largest |
  |---|---|---|---|---|---|
  | paint_grad: gradients | 0.01 | 0.29 | 0.32 | 2.6 | 5 |
  | paint_fx: shadows, glows, blurs | 0.04 | 0.21 | 0.76 | 7.8 | 14 |
  | paint_note: a layer blurred whole | 0.01 | 0.29 | 0.73 | 3.5 | 11 |
  | paint_fox: imported, clips and masks | 0.01 | 0.09 | 0.47 | 2.5 | 8 |
  | paint_paper: images | 0.02 | 0.39 | 0.90 | 10.8 | 20 |
  | the design's landscape | 0.02 | 0.32 | 0.70 | 7.3 | 22 |
  | the design's calculus | 0.06 | 0.31 | 0.67 | 6.2 | 14 |
  | paint_inner: inner shadows | 0.08 | 0.08 | 2.53 | 21.0 | 36 |
- [x] (2026-12-24) **What sample places cost on lit frames,** the exact renderer against itself, RMS over the frame in codes, 480 by 270:

  | Frame | 4 places | 8 | 16 | 64 |
  |---|---|---|---|---|
  | diorama 300 | 3.8 | 2.5 | 1.8 | 0.7 |
  | gearbox 300 | 2.6 | 1.9 | 1.5 | 0.75 |
  | classroom 300 | 2.3 | 1.4 | 1.2 | |

  Beside edges, a highlight far brighter than white can fill a sliver of a pixel on `gearbox`'s metal rims; light is averaged before the look, so the pixel is near white (214 in the worst), and whether a set of places finds it is luck: 8 come close there, 4, 16 and 64 do not. It is rare: 10 pixels of the frame are over 16 codes off at every count, none over 40.
- [x] (2026-12-24) **The same paints at 1920 by 1080** (the worst of three frames a scene; exact within 0.25 code everywhere, none unproven). RMS in codes in flat places and at edges, the thousandth part that is farthest off, and the largest:

  | Scene | Flat | Edges | 99.9% | Largest |
  |---|---|---|---|---|
  | paint_grad | 0.29 | 0.46 | 1.2 | 7 |
  | paint_fx | 0.22 | 0.35 | 1.6 | 12 |
  | paint_fox | 0.10 | 0.51 | 0.8 | 7 |
  | paint_paper | 0.29 | 0.30 | 1.6 | 6 |
  | target_calculus | 0.29 | 0.36 | 3.9 | 11 |
  | target_landscape | 0.26 | 0.33 | 3.2 | 8 |
  | target_cell | 0.28 | 0.40 | 4.4 | 15 |
  | paint_note | 0.29 | 0.53 | 0.9 | 7 |
  | paint_inner | 0.10 | 1.73 | 12.0 | 37 |

  An RMS of 0.29 is rounding to whole codes alone. So 2D paints are right at the size that is watched, but for the inner shadow's edge, the fault known from the small frames, whose repair (`Atop`) comes with the 50th landing. `target_cell` is a little too light along its rims (34,000 pixels by 0.4 code in the mean, 15 in the worst), likely the same fault, to be seen on that head. `paint_note`'s third frame, a blur of 0.13 pixel over blurs, is drawn at 480 by 270 alone so far (1.27 at edges, 14 at the most).
- [x] (2026-12-24) **Lamps, second look** (`c5/surface-light` 70b9ef0e7, twelve frames at 480 by 270). The bright specks at edges in two of the frames are gone; the cause was light read for other surfaces when a frame was drawn a second time. RMS over the frame, in flat places and at edges, in codes:

  | Scene | Whole | Flat | Edges | Mean R, G, B |
  |---|---|---|---|---|
  | diorama, 4 frames | 3.6 to 3.8 | 1.2 to 1.4 | 5.8 to 6.0 | +0.7 +0.3 +0.3 |
  | classroom, 4 frames | 5.5 to 7.2 | 3.2 to 4.0 | 9.2 to 11.4 | +0.2 +0.4 +0.5 |
  | gearbox, 4 frames | 11.1 to 11.4 | 5.9 to 6.4 | 19.3 | +3.7 +3.5 +3.2 |

  `diorama` and `classroom` lie at what four sample places a pixel cost at edges. In `gearbox` and on `classroom`'s walls it is still the sky's light, whose cure is on another branch; the twelve are drawn again with it.
- [x] (2026-12-24) **`hub_gear`** 894 and 1595 (engine of the 48th landing, 480 by 270): RMS 19.5 over the frame, 5 to 6 in flat places. The exact picture is nearly black inside the hub, the engine lights it as if the whole sky reached it, since nothing in the 48th blocks the sky. It is the hardest frame there is for `c5/surface-light`'s sky and is drawn with it next.
- [x] (2026-12-24) **Lamps, third look: the sky's cure** (`c5/sky-key-views` dfcfb2201, a trial head whose tests are still running; 480 by 270, RMS in codes):

  | Scene | Whole | Flat | Edges | Flat before the cure |
  |---|---|---|---|---|
  | diorama, 4 frames | 3.1 to 3.3 | 0.6 | 5.2 to 5.5 | 1.2 to 1.4 |
  | gearbox, 4 | 4.8 to 5.0 | 1.4 to 1.5 | 9.0 to 9.3 | 5.9 to 6.4 |
  | classroom, 4 | 4.7 to 6.5 | 2.4 to 3.4 | 8.1 to 10.3 | 3.2 to 4.0 |
  | hub_gear, 2 | 5.1, 5.7 | 0.3 to 0.4 | 8.2 to 9.0 | 4.7 to 5.9 |

  Left: dark metal tubes in `classroom` too light, `gearbox`'s wheels behind the glass, a dotted border of a soft shadow. Else it is edges at four places a pixel.
- [x] (2026-12-24) **What a viewer sees of it** is measured from these pictures by `C11` (`perf/c11/stretch.md`): a model of human judgement of video, 10 for no difference, 9.75 the floor's first value, at the worst place of a frame. Four places at an edge cost 9.66 to 9.75 there, eight 9.80 to 9.89.
- [ ] **What a surface mirrors:** the light definition's new section, drawn by `exact-3d` behind a switch: `gearbox` and `classroom` 300 and `hub_gear` 1595, each beside the same frame by today's definition. It is the target of the engine's mirrored rays (`3d-light`), and the owner sees the pair with the engine's cost.
- [x] (2026-12-24) **Layers in the world, 2D** (`c4/world-pass` f18ac8c4f8 on the L4, scenes u1 to u4 at 960 by 540 with a shutter of 180 degrees, thirteen frames; drawn exactly by `exact-2d` from the camera's page, its own arithmetic): no layer stands off, in place, size, blur, order or brightness. RMS over a frame 0.02 to 0.40 code, in flat places at most 0.27, which is rounding; at edges 0.16 to 0.76; the thousandth part farthest off 0.3 to 5.6; the largest 12. What differs is the dark rim of a soft disc and single pixels on sharp moving edges, both known to `C4`, the first halved since.
- [x] (2026-12-25) **The moving stretch:** 24 neighbouring frames each of `gearbox` and `classroom` (300 to 323, 480 by 270, 180 degrees of blur, 16 instants, 0.5 code, another seed each), `~/.local/share/palladion-exact/stretch/` on the MacBook. `C11` judges a build by it (`perf/c11/stretch.py`, `stretch.md`). The trial head dfcfb2201, in motion, where 10 is no difference and 9.75 the floor's first value at the worst place:

  | Scene | Whole | Worst place | What flickers or crawls alone, worst place |
  |---|---|---|---|
  | gearbox | 8.75 | 7.33 | 8.87 |
  | classroom | 7.54 | 5.18 | 5.23 |

  So `classroom` flickers: thin bright edges in the dark, polished metal, the dotted border of a soft shadow. Eight frames say the same as 24 within 0.3.
- [x] (2026-12-25) **How far a mirrored chain has to be followed,** against 8 steps, the largest mean error of a block of 12 by 12 pixels in codes: `gearbox` 0.4 after 2 steps, `classroom` 1.3, `hub_gear` 5.5 (1.4 after 4). `3d-light` lets the engine's chain go on to a fourth step where the thing met still carries enough light.
- [ ] **The light's rule changed with the 50th** ("What a sky sends on"): the pictures of scenes with a sky or an environment are drawn again, records say `sky_sent_on`, and none is compared across it.
- [x] (2026-12-25) **2D paints of the 50th's line** (4c559eef52, on processors): the inner shadow's dark line is gone (`paint_inner` 36 at 1920 by 1080, drawn exactly again from the new package: 0.10 in flat places, edges 1.6 to 0.32 RMS, largest 37 to 14); the other scenes as before or slightly better. Found by looking: a card whose fill goes to an opacity of 0.3 turns grey all over under an inner shadow, right by the definition and wrong to the eye, since the shadow is made from the fill's alpha and not from the outline; it is with `C2`. `target_cell`'s rims are clipped highlights and stay for the importer.
- [x] **`I4` has a new pixel (2026-12-25): the look at each place.** Found by `C4` on a lamp that crosses the bare background and turned grey (code 121, 230 before a black wall). `C9` read the rule twice: opacity weighed by light and no case distinction in the look's toe; and a shown colour brighter than white would have been darkened by what moves before it (1.4 where 2.6 is right), so the weight between the two readings is held to 0 to 1. Built the same day (`exact-3d 14`, not reviewed yet): every picture brings both rules from the same points, and what the look of a noisy mean may still be off by is in its error (`look_bias`, 0.02 to 0.15 code). It costs 1.25 to 2.1 times the old rule. In still frames it changes 5.5% of the values of `gearbox` and `diorama` and 13% of `classroom`'s by over a code (RMS 3.0, 1.7, 2.3; up to 82 at a bright edge). A light that fewer than one point in 5,000 reaches can be missed without a word; `--least` raises that. The large mirror pairs, the crops, the stretch and the rest of the first set are drawn by it. The engine has it from the 51st, still and blurred frames together (`c4/look-order`).
- [x] (2026-12-25) **The twelve lit frames by the 50th's light** are drawn (480 by 270, 0.25 code, the old pixel rule), with `hub_gear` 1595; the engine's follow when the 50th has closed.
- [x] (2026-12-25) **`paint_note` 133 at 1920 by 1080** (6759 s on 8 threads): flat 0.27, edges 2.3 RMS, largest 21, against 0.2 to 0.4 at frame 111. It is the moment at which a whole note starts to blur, by less than a pixel: the engine blurs the finished pixels, and a dotted row of small errors runs along each outline, with no shift and no change of width. Nobody sees it in a still; it is the one 2D paint whose edges aren't at rounding.
- [x] (2026-12-25) Limits to keep out of comparisons, named by the engine's authors: pixels more than about two outside a net's triangles; a field's border in the last cell of its pictures; an outline with a soft edge where it crosses itself; fine grain pixel by pixel, which the engine reads once a pixel (its mean over some pixels counts).
- [x] (2026-12-25) **Soft edges and light on a flat drawing**, both new with the 50th, at its candidate 4b3ac101a7 on processors, against `exact-2d` 1970e3b9bf (RMS in codes at 480 by 270 and 1920 by 1080, three frames each):

  | Scene | Flat | Edges | Largest | Seen |
  |---|---|---|---|---|
  | paint_edge (no grain) | 0.10, 0.15 | 0.45, 1.2 | 12, 19 | a soft edge's outline is taken as a polygon: about 0.35 pixel too far in at 1080 lines (with `C2`) |
  | paint_lit (clean borders) | 0.05, 0.06 | 0.8, 0.34 | 18, 7 | nothing |
  | the same with grain and strokes, means over blocks of 24 pixels | 0.03 to 0.5 over the frame | | 0.3 to 3 | grain is read once a pixel, as said |

  `paint_fox` and `paint_grad` at that head as before (edges 0.31 to 0.37).
- [x] (2026-12-25) **Closed forms on the 50th:** the lit sphere's expected picture still had the shading before the light page (up to 2.6 codes off); worked out again from the page, checked by a second derivation, and an L4 agrees within a code. All 29 closed-form fixtures pass there.
- [ ] **A picture as the sky** (51st) is on the light page; `exact-3d` builds it after cut solids.
- [ ] **All the light:** a second exact picture of a lit frame, with everything that surfaces throw on one another (light page, "All the light"). It judges the page's own rules, which a picture by the page cannot: `C12-film-light`'s path tracer showed that the automatic fill was two to three times too strong. `exact-3d` builds it on its chain of mirrored neighbours; pbrt with many bounces and `C12-film-light`'s pictures check it. The owner's large mirror pairs become three pictures a frame: today's rule, neighbours in the mirror, all the light. From the 51st the fill's guesses are likely to give way to light that the build traces (`3d-light`), and no large set by automatic fills or skies is drawn before that is settled.
- [x] (2026-12-25) **Lamps, fourth look: the 50th's candidate** 4b3ac101a7 on an L4, by the new light, new lamps and new packages of the three scenes, so not one to one with the third look (480 by 270, sharp, the old pixel rule on both sides; RMS in codes):

  | Scene | Whole | Flat places | Edges | Mean |
  |---|---|---|---|---|
  | diorama, 4 frames | 4.0 to 4.1 | 0.35 | 6.3 to 6.5 | +0.2 |
  | gearbox, 4 | 4.1 | 1.1 | 6.3 to 6.4 | +1.1 |
  | classroom, 4 | 7.9 to 9.4 | 0.9 to 1.5 | 10 to 11 | +1.2 to 1.4 |

  The light's head 383ae9ed84 gives the same within 0.02. No shift at edges (under 0.04 pixel). What is left has names: in `classroom` the metal trays under the desks are a flat grey, up to 27 codes too light, where they should show a dark band, and the chairs' tubes lose their dark rims, since what a metal finds open of the sky is kept in eight numbers; the border of the soft sun shadow is notched; in `gearbox` the wheels behind the glass are up to 12 too light at the lower rim. The mirrored rays of the 51st are the cure for the first. `hub_gear` 1595, from the right package since 2026-12-25, against 383ae9ed84: 5.6 over the frame, 0.31 in flat places, 8.1 at edges, nearly all of it spokes about a pixel wide. (The candidate leaves this scene's sky open and the exact picture darkens it, so it isn't compared.)
- [x] (2026-12-25) **Neighbours in the mirror, two small pictures** (`gearbox` and `classroom` 300, 480 by 270, the 50th's light, old pixel rule, 0.5 code), each followed to the end of its chain. RMS over the frame in codes, and at edges:

  | Against the whole chain | gearbox | classroom |
  |---|---|---|
  | Only the sky in the mirror, exact (today's rule) | 10.7, 16.7 | 8.8, 10.9 |
  | One neighbour, exact | 2.4, 3.8 | 1.7, 2.1 |
  | Two neighbours, exact | 0.9, 1.4 | 0.5, 0.6 |
  | The 50th's candidate, which mirrors only the sky | 10.0, 15.5 | 9.2, 11.3 |

  So what a metal mirrors is now the largest thing missing from these pictures, more than all that the engine gets wrong by today's rule in `gearbox` (4.1). The first neighbour brings nearly all of it; after two, what is left lies in 1 to 2% of the pixels.
  By `benchmark-evidence-audit`'s model of a viewer, worst place of the paused picture (the floor is 9.75): only the sky 6.65 and 6.32, one neighbour 8.84 and 9.54, two 9.68 and 9.87. So one isn't enough and two nearly are.
- [x] **Lines and points in space** are on the light page, confirmed by `C12-lines-3d`, and drawn by `exact-3d` (`c9/exact-3d-lines`); compared below.
- [x] (2026-12-25) **All the light against pbrt** with 200 bounces, ten cases (five lamps, two surfaces): the whole light agrees within 0.032%, eight of the ten within 0.010%. Where single pixels of rough metal lay 8 to 24% above pbrt, pbrt was short of samples (a million a pixel give our value). The same look found two pixels of 32,640 that lack the bounced light and state no error for it; `exact-3d` looks for the cause, and no large picture with all the light is drawn before it is mended.
- [x] (2026-12-25) **In motion, `classroom` 300 to 307** (480 by 270, the whole 180° shutter, 0.5 code), the 50th's 9366e9e6f2 by the old pixel rule: RMS 7.8 to 8.0, flat places 1.0, edges 9.6 to 9.8, mean +1.2, the same as standing still. By the new rule the same frames are 8.6, and 1.9 too light in the mean. `gearbox` 300 to 307: 3.9 to 4.0, 1.1, 6.1 to 6.2, mean +1.1, again as standing still; 4.4 to 4.5 by the new rule. So motion adds no error of its own in either.
- [x] (2026-12-25) **Neighbours in the mirror, `diorama` 300:** only the sky, exact, 3.0 over the frame; the 50th's candidate 4.8. The water along the far shore is 13 codes too red in the engine, where the exact picture with the sky alone is 5 too dark: the engine takes the sky's mean where the mirrored direction is shut.
- [x] (2026-12-25) **All the light in whole scenes, against `C12-film-light`'s own path tracer:** frame 300, 480 by 270, their packages. `gearbox` is 0.22% darker in the median block and 0.39% RMS about that, `classroom` 0.6% and 0.77% (its window left out: the background isn't in our light). The gap grows with the number of bounces, about a quarter of a percent each, and is under half a code in the picture. The pixels that lacked bounced light are mended: a pixel now learns from what its neighbours' first points found. `--light all` may be used.
- [x] (2026-12-25) **Solids cut open,** nine frames of `c5/cut-open` bbc7e2bb92 (balls in balls, a slab, the duck; 480 by 270, old pixel rule): RMS 1.3 to 2.2 codes, flat places 0.1 to 1.5, edges 4.1 to 6.7. Every face stands where it should with the right body's colour, nested rings too, and no rim shows a line. What differs is the light's and the four places' at edges. To be drawn again on the 51st's line.
- [x] (2026-12-25) **The Ball lamp** (`c9/exact-3d-ball`, beside `c5/local-lamps`): every closed form of the light page met, the half shadows within 2e-3 and the rest within 2e-5; pbrt's sphere light agrees within 0.01% of the light, on matte and on rough metal. `3d-light`'s three scenes (a bare ball, a lantern and a candle, five cones) are drawn exactly to 0.5 code; against them `c5/local-lamps` 74cf60abd4 is 1.6, 3.7 and 2.5 RMS, flat places 1.1, 0.4 and 0.3: the lamp's light, cones and half shadows are right, and what is left are edges, the highlight's shadow on a glossy table (a strip up to 17 codes too dark), and a line along a wall's foot.
- [x] (2026-12-25) **Densities** (`c9/exact-3d-air`): all five kinds within 2e-4 of white against 200,000 small steps on 40 lines through up to ten of them and three panes. The 51st's f3c287e7c4 against them: 0.63 (lights over a lit scene), 0.27 (words before halos), 0.64 (moving, whole shutter), 1.45 (ground mist with two panes). The air itself is right to rounding; the panes are up to 4 codes too light with or without mist, which is see-through surfaces' and with `3d-light`. They showed a fault in root `I4`'s formula, mended there: shown things that stand before a light were taken for ground beside it, so a half-opaque white card before a white-hot glow came to 191 where 255 is right. The engine draws the mended form from the 52nd; until then its table states the difference (shown things in space alone: what is drawn on the frame is laid on the finished picture and has no such fault, by `C4-frame-output`'s reading).
- [ ] **Materials written as shaders, painted surfaces included:** refused by name, so unproven. `C12-package-shaders` writes the page, `3d-light` gave what arrives as formulas. The exact picture asks the author's code at every place and instant; the engine asks once a pixel, at the shutter's middle, and the table states what that costs.
- [ ] **The new `film` look of the 52nd** (the owner's choice, 2026-12-25): an exact picture holds its places after the look, so those under `film` are drawn again when `C4-frame-output`'s page of the definition stands. A run then takes several looks from the same samples, and a record names its look by version.
- [x] (2026-12-25) **In which primaries light is worked out** ([ledger](../ledgers/2026-12-25-p1-c9-render-primaries.md)): with sRGB's, an ordinary room is off by 1.15 in the median and 3.5 at the 95th percentile (CIEDE2000) from 34 wavelengths, with Rec. 2020's by 0.41 and 1.3. `classroom` in daylight differs by 0.8 at the most between the two, which nobody sees; it takes a coloured lamp on a strong paint. The change goes in with the 52nd, with the new `film`, so that lit pictures move once; the light page has the rule. The exact renderer gets it as a switch, and the owner's four large pictures that are left wait for it.
- [ ] **The air with all the light** (the light page, 2026-12-25) and **light inside things** (`3d-light`'s section; six of its known answers walked again with a program of C9's own, all within their error): stated, refused by name until drawn, after materials written as shaders.
- [x] (2026-12-25) **Mirrored neighbours in motion,** frames 300 to 303 of both films (480 by 270, the whole 180° shutter, 1 code), the 50th's 9366e9e6f2 by the old pixel rule: `classroom` 9.2 to 9.3 RMS, `gearbox` 9.9, as standing still (9.2, 10.0). Of that the missing neighbours alone are 8.9 and 10.7. These frames judge the first engine with mirrored rays in motion.
- [x] (2026-12-25) **Coat, brushed metal, cloth and hair** drawn by `exact-lobes`, a second builder (`c9/exact-3d-lobes`). Hair's function is pbrt's within 1.4e-4 once pbrt has the true Bessel function; brushed metal agrees with pbrt's pictures within 0.02%; cloth's closed forms are MaterialX's. A coat and cloth over a base have no outside judge that defines them this way. Reading them from a package follows.
- [x] (2026-12-26) **The 51st's head** a294acd576, on processors, by the old pixel rule. 2D at 1920 by 1080, eleven scenes: 0.03 to 0.39 RMS, flat places at rounding, the largest 15 codes at single pixels of an edge; soft edges (`paint_edge`) 0.19, before 0.45. Lit 3D at 480 by 270 by today's rules, as the 50th: `classroom` 7.9 to 9.4 (flat 0.9 to 1.5), `gearbox` 4.1 (1.1), `diorama` 4.0 (0.35), `hub_gear` 6.3 (0.4); nearly all of it lies on edges, which wait for `c4/look-order`, and in what mirrors, which waits for the mirrored rays. `paint_inner` and `paint_lit` mean something else in the 51st's packages and are drawn exactly again. (A lit frame of 1920 by 1080 takes Mesa's driver over 20 s, where the engine's guard against a hung device stops it; such frames want a graphics card.)
- [x] (2026-12-26) **The 51st's paints, drawn exactly again** (a294acd576's own packages, schema 67; eight frames at both sizes, stated error 0.25). At 1920 by 1080: `paint_inner` 0.13 to 0.14 RMS, `paint_lit` and `paint_lit_grain` 0.08, flat places 0.05 to 0.11, 99.9% of the pixels within 0.9 code; the largest, 14 codes, is a single pixel. At 480 by 270: 0.18 to 0.29. The blue light on the right rims of `paint_lit`'s pot is what the package asks for: the exact picture has it too. `paint_edge_grain` is 1.2 and 3.2, flat places 0.10: it is the grain in its soft edges, which the engine reads once a pixel (a limit already named).
- [x] (2026-12-26) **What a mirrored neighbour is worth to an eye,** by `C11`'s viewer model on the landed 50th (`benchmark-evidence-audit`): `diorama` 300 against the exact picture with neighbours in its mirrors 9.61 over the frame and 9.16 at its worst place; against the exact picture with the sky alone 9.61 and 9.13. Neighbours count for up to half a point in one place (9.40 against 9.87) and for nothing over the frame. The landed 50th differs from the head compared here only by rounding (at most 0.26 RMS in fourteen of fifteen stills).
- [x] (2026-12-26) **The air as it is shown** (`air_shown`: a cone and two glows written as light, a mist, a card, a ball and a box; f3c287e7c4, 480 by 270, one step): 0.72 RMS by the old pixel rule, flat 0.46, 99.9% within 7.6 codes. The largest, 100, is a pixel at the tip of the cone; the rest is where the ball touches the floor, a few codes. The beam and the glows stand before and behind the card as their depths say. So all five scenes of the air agree but for the panes of glass, which are up to 4 codes too light in their own colour (`air_haze`, with `3d-light`).
- [ ] **What the exact renderer draws next, in order** (2026-12-26): lines in space; the finish, before all else once `C4`'s page for it stands (`2026-12-26-c4-finish.md`), since from the 52nd every lit 3D scene has one by default and a frame with one is refused; cuts, on the 52nd's line; then what the 53rd states of bodies and sheets. Until the finish is drawn, lit frames of the 52nd are judged with it turned off. The picture is drawn without the film's grain, which is judged by its statistics.
- [x] (2026-12-26) **Rec. 2020 light in a room made to show it** (3d-light's `routes`: a dyed wall, coloured lamps, strong balls, a mirror; 480 by 270, one step, exact pictures by the page with neighbours in mirrors). The change from sRGB's primaries to Rec. 2020's is the same in the engine as in the exact pictures, place by place: on the green wall +16.7 codes of red in the engine and +15.5 exact, blue ball +3.4 and +3.1, red ball −4.3 and −4.2, none on drawn cards, nearly none on the wall and floor in white light. So the change is right, and in a room like this one it can be seen. Against the exact picture the engine (that of 2026-12-25, look `film`) lies 1 to 2 codes off on walls, floor and pane, up to 6 on the steps of thin panes and 4 to 13 on the glossy balls, which mirror their neighbours only in the exact picture; the mirror and the gold ball are black in that engine for the same reason.
- [x] (2026-12-26) **Materials written as shaders** (`materials` 0: a marble ball and ring, a board of rings; c81f8206f3, light over Rec. 2020, `film-2`): the floor and the ball 0.4 to 0.8 of a code apart in the mean, 1.0 to 1.4 RMS in smooth places; the red ring up to 4 codes too light in green and blue in its darker parts, a white light of up to a hundredth of the paper's white that lies along the rims of ring and ball, seen at a grazing angle. The board's hard edges differ by up to 155 codes in single pixels, since the engine asks a material once a pixel: an author has to soften them by `at.pixel`.
- [x] (2026-12-26) **The finish** (`finish-1`, by `C4`'s page) **and the looks** `vivid-1` and `soft-1` are drawn in lit frames, from the pages alone (`c9/exact-3d-lamps`); two scenes of `C4`'s are compared next. **Planes that meet** are taken by the ray in 2D (`c9/exact-2d-rays` 707bd919da, after the 52nd); no pixel is marked as unproven for that reason any more.
- [x] (2026-12-26) **The finish, compared at 1920 by 1080** (default set `film`, no grain, `film-2`, Rec. 2020; `c4/glare` bfae1309cc on an L40S, one step, stated error 1). A pale wall under a strong lamp (`wall`): 0.81 RMS, flat 0.40, 99.9% within 12.8. A paper lantern on a glossy table (`lantern`): 3.45, flat 2.3, 46. *The finish itself agrees:* where the two pictures agree to a code without it, they do with it to 0.4 RMS, 0.3 of which is dither. Drawn paper on a lit page gives no glow, in both (`exact-3d`). *What differs is the light:* the edges of the lamps' soft shadows on the wall, with noise and bands of up to 13 codes over 8 by 8 pixels; and on the table the shadows that cups cast in the lamp's glint, up to 68 codes too light in the middle and 52 too dark beside it, since the exact cup hides the mirrored lamp where the engine turns its shadow as the matte one's. With `3d-light`; it is the only thing in the picture that shows at arm's length.
- [ ] **Clear things that bend light, for the 53rd:** the light page says them so that they can be drawn ("Clear things that bend light", with known answers), confirmed by `3d-light` and by the engine's builder on 2026-12-26. `exact-3d` draws them after the cuts, lamps' light gathered from the lamps' side. First scenes: a tumbler with water and a straw, a cut stone, frosted glass, a pool. **Edges in a material written as a shader:** the engine will ask such a pixel at several places (`C12-package-shaders`, 53rd); the bar is the viewer model on a slow camera move, on the board of rings with a line a third of a pixel wide.
- [x] (2026-12-26) **The same two scenes on HDR10** (PQ, 1920 by 1080, `film`, no grain). The engine's first frame out of its 10-bit film (`c4/glare` before the slow beginning of the bloom, HEVC, colour at half size) against the exact pictures by the same rules; numbers are 10-bit PQ codes of luma, and hold the encoder's loss. Pale wall: 1.92 RMS, median -0.1, under 0.9 RMS on the lit wall. Lantern: 6.76 RMS, median -0.1, and its worst places are those of the sRGB pair (the glint in the cups' shadow, up to 83 codes over eight pixels). So the brighter screen adds no difference of its own; what is left is the lamps' shadows.
- [x] (2026-12-26) **The finish pair by the viewer model** (a frame at rest; 9.75 is the bar at a frame's worst place). Lantern 9.66 whole, 7.28 at its worst place, the glint's shadow under the middle cup, and four more places under the bar; wall 9.75 whole, 8.39 along the soft shadow's edge. Both are the lamps' samples and are taken up in `c5/many-lamps`.
- [x] (2026-12-27) **The 52nd's 2D** (b41f4673b9, schema 72, on processors): twenty scenes with exact pictures at both sizes are as in the 51st, to 0.01 RMS: 0.03 to 0.39 at 1920 by 1080, but for `paint_edge_grain` (1.2, its known limit). Two scenes mean something else since then, both on purpose, and were drawn exactly again from the 52nd's own packages: `fourier` (a readout's number keeps its own size), 0.13, and `paint_paper` (a picture turns with the board it is painted on), 0.30. `exact-2d` also draws a flat frame's finish and HDR10: against `C4`'s three flat scenes tints and dark corners agree but for dither, and glare is about a code darker in the engine 30 to 60 pixels beside its lamp, inside what `C4`'s page states.
- [x] (2026-12-27) **Lines in space** (`c12/lines-3d` 5f75ec2b15; grids, axes, a curve that changes width and colour, a thread of light, a hairpin, rings thinner than a pixel, a fan that adds, scattered points; 480 by 270, `film-2`, stated error 0.5). At rest 3.5 RMS, in motion 3.1 by eight steps and 3.3 by two views. The lines themselves agree, wide and narrow, before and behind the pane: what differs there are single pixels of an edge, up to 100 codes where three of them meet at the hairpin's tip. What is left is the light under the balls, 1.3 to 1.6 RMS in smooth places, which is the sky's and not the lines'. In haze the two disagreed about a *shown* line, which the page let shine through unchanged; the engine's way is the better one, the page is changed, and that picture is drawn exactly again.
- [x] (2026-12-27) **The 52nd's final head** 9b58bda1da (schema 80): all 2D of the set, 109 pictures, as above; two more scenes changed on purpose and were drawn exactly from the new packages: `rotation` 396 (a moving frame goes evenly for the eye) 0.09 RMS at 1920 by 1080, and `paint_lit` with **shadows on forms** 0.08, with torn edges 0.19, where 125 single pixels are left. `paint_grad` 92, a gradient of two colours on its way to one of three, goes another way since `C3`'s row and was drawn exactly again: 0.29.
- [x] (2026-12-27) **The lamps' soft shadows in the 52nd:** on the pale wall the noise and the bands that showed at arm's length are gone; the soft edge is within a code or two of the exact picture along its middle. Twenty-eight lit stills of eleven scenes were looked at; a dotted mirrored edge on `gearbox`'s washers was found and mended before the head closed.
- [x] (2026-12-27) **The light that surfaces send on, measured by the build** (new in the 52nd, in place of the automatic fill), is on the light page with a known answer and in the exact renderer, from the page alone. Every lit exact picture of before has the old fill and judges no engine of today; `compare.py` refuses such a pair. Being drawn from the 52nd's packages: `wall` and `lantern` at full size, then `classroom`, `gearbox` and `diorama` by the page and by all the light. The second tells how good the measured light is.
- [x] (2026-12-27) **The measured light against all the light, first scene** (`routes`, 480 by 270, Rec. 2020; the exact picture lacks rows 135–179). Matte surfaces lie within 1.5 codes of it (back wall −0.2, green wall +1.3, the pale box −0.7, the shadow beside the mirror +0.5); with `fill_light=0` they are 4 to 10 codes too dark, the shadow 22 to 37. What is left is in what glossy things mirror: balls of roughness 0.5 up to 17 codes too dark underneath (the engine fades mirrored neighbours from 0.4 to 0.55), see-through panes in a mirror 5 to 20 codes darker than the page has them, dotted edges in a polished mirror at 1080p too, drawings on cards missing in mirrors (the authoring page says so). Sent to `3d-light`; classroom, gearbox and diorama follow.
- [x] (2026-12-27) **The second scene by all the light: an orange box on a pale floor under a sky** (480 by 270, the 52nd's engine, no finish). 3.3 codes RMS over the picture; sky, open floor and the box's top within 2 codes. Near the box: the sunlit side lacks the floor that it mirrors at a flat angle, −23 in green and −34 in blue, because mirrored neighbours fade out from roughness 0.4 to 0.55 and 0.5 is every solid's default (at 0.39 the engine has that light); the shaded side doesn't darken towards its foot, up to +18; the shadow is up to +14 too bright at its outer part. By the page's rule (measured light at 64 places, neighbours mirrored at every roughness) the picture is 1.9 RMS off all the light and the engine 2.4 off the page: the foot of the shaded side and the box's red on the floor are the rule's lack (near light), the pale sides and the shadow's bright outer part the drawing's (what wide lobes mirror).
- [x] (2026-12-27) **`wall` by the 52nd's rules** (1920 by 1080, with the finish; the exact picture now mirrors neighbours). Lit wall, box fronts and shadow cores within 0.1 code; 0.56 RMS without the ball and the dark box. By the viewer model the shadows' worst place is 9.34, from 8.39 before the 52nd: the engine begins to lighten two pixels before the exact edge does. The worst of the picture is the dark box's side, 7.20: at a flat angle beside the bright wall it mirrors it in the exact picture, at roughness 0.9, and not in the engine (up to 31 codes).
- [x] (2026-12-27) **Effects on the whole picture by a package's own shader** (`c9/exact-2d-80` aa34c54c22; stated error at most 0.24 at every pixel): `print` with grain and halftone, sharp and over the shutter, `growth`, `relief` and `rank_case`, each at both sizes, against the 52nd's final head on an L4: 0.19 to 0.31 RMS, half of that the rounding to 8 bits; 99.9% within 1.1 codes but for `relief` at 480 by 270 (4.0). Single pixels lie further off (`print`, 57) where the author's code draws a hard edge.
- [ ] **What the exact renderer draws from the 53rd on:** `c9/exact-2d-53` a60b65b6b5 (finish and HDR10 of frames without 3D, layers in the world among them) and, after the insides' schema, `c9/exact-3d-53` 7c4840e9ba (#1118: cut faces and insides, clear bodies, colour scales, meshes that change over time or bend with a rig). Still refused by name: surfaces that read what a shader makes (the sea), and a posed mesh under copies, a cutter or a body's shader. `exact-2d` goes through the 52nd's other new drawings (figures, maps, field paints, views, footage, paints by shaders).
