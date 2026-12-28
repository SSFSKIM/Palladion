# What keeps its direction through a thin sheet: where the work stands

Palladion-advisor's agent for clear solids, 2026-12-28. Branch `c12/sheets-55`. Stopped by the owner's pause of new work, before its first picture. **Nothing here has drawn a picture yet, and this head was never built.** Nothing of it is offered to a landing.

The aim: a painted window throws its colours on the floor, a curtain shows the tree behind it as a soft shape, a leaf against the sun shows the shadow of the leaf behind it. The even part of a sheet (what it scatters to all sides) is 3d-light's, on `c5/sheet-wip`. This is the rest: the share that goes on in its own direction, a little spread.

## What an author says

`translucent_spread=` on anything that has `translucent=`: a number from 0 (as clear as painted glass) to 1 (all of it even), or a name: stained glass, frosted glass, voile, silk, linen, tracing paper, tissue, parchment, leaf. In the package it is two numbers, `TranslucentStraight` (103: how much keeps its way) and `TranslucentRoughness` (104: how wide it is spread). The names' numbers are first guesses and wait for pictures.

## The form

- *Seen through the sheet:* what keeps its way is a mirror's lobe sent through, by the same rays that a polished surface asks with. Up to a lobe of alpha .15 it shows shapes; from .15 to .3 it fades into closed forms, so a tissue or a leaf shows the glow of what is behind it and no shape.
- *Light on other things:* to a lamp's rays a sheet stays opaque, and `engine.passed` lays what comes through into that shadow. For each pixel and each lamp that a sheet stands before, 4 rays go toward the lamp, turned aside as the sheet would turn them; where one meets the sheet it bends to the lamp. Neighbours share what they found, no further than the light's own softness hides. A frame without such a sheet has no such node. Three qualities: 4 rays, 2 rays, and 1,024 rays with nothing shared, for tests.
- *In mirrors:* a thing met by a mirrored ray asks for the same light along its way to the lamp.
- *With all the light:* paths find a small lamp behind a sheet almost never, so a matte surface asks for it by a ray of its own through the sheet, and a path leaves out what was found so. Two sheets that both turn light aside are left to the paths.

## What was built and run

| what | state |
|---|---|
| both numbers in the package, the SDK's word and its tests | tests run once on a Mac: 11 of 13 passed; the two that failed are mended and weren't run again |
| the straight part in the lit view, in mirrors and in paths; `engine.passed` | on the old base (`c12/sheets-straight`, 6bba56b3cb) all of it compiled; no picture was drawn |
| the join with the clear solids on the 55th and `c5/sheet-wip` at 0890246a56 | conflicts settled, never built |
| light through sheets in mirrors, and the paths' own ray | written on this branch alone, never built |
| `pld_render_sheets_gpu_test`: known answers, few rays beside many, both beside all the light, and in a mirror | written, never built |

No time was measured: neither a frame's, nor a pipeline's compile time.

## Next steps, in this order

1. Build `c12/sheets-55` ([build.sh](2026-12-28-c12-light-through-sheets/build.sh), then [look.sh](2026-12-28-c12-light-through-sheets/look.sh), which runs `pld_render_sheets_gpu_test` and draws the shots), and run the Python tests of `test_translucent.py`.
2. Draw the seven trial shots of [trials.py](2026-12-28-c12-light-through-sheets/trials.py) (a painted window from inside, the same with black walls, a lampshade, leaves against the sun, a tree's shadow on a curtain and through it on the floor, a painted cloth under one lamp and under four). Each as a film has it, with `PASSED=1024.0`, and by `pld-traced-frames`. The bar: no hue in a patch off by more than 3 codes, no edge visibly harder or softer than the reference.
3. Times on an L4 with one lamp and four; the bar is one lamp's shadow pass for each lamp with a sheet before it. Compile times with an empty cache.
4. Join 3d-light's proved head of the even part. Whoever joins second gives `behind` in many.slang all lamps for a sheet, with a test of a sheet under more than eight lamps and one behind it.
5. Tell C5-cinematic-3d the head at which the sun shows through its linen as a soft bright place; tell C12-film-light, C12-densities, exact-3d and phase1 the form.

## Known limits, as designed

A polished floor shows no highlight of the coloured patch but what its mirrored rays find; light shafts in the air behind a coloured window stay white; a patch on the floor doesn't light the room outside `--light all`.
