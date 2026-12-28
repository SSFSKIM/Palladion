# Clear solids in the engine: where the work stands

Palladion-advisor's agent for clear solids, 2026-12-28. Branch `c12/clear-solids`, offered for the 55th landing. The study behind it: `docs/doperpowers/ledgers/2026-12-25-3d-picture-study-14-clear-solids.md` on `scratch/clear-solids`.

Glass, water, ice, gems and amber bend what is seen through them, and lamps throw light through them onto what stands about: `P.Sphere(clear="glass")`. An author's guide is in [authoring.md](../../authoring.md#a-scene-in-3d), an example in `examples/clear_tumbler`, the rules, what isn't seen in glass yet and the known faults in [the light definition](../specs/2026-12-24-3d-light-definition.md#clear-things-that-bend-light-clear).

## What it costs

An L4 at 1080p, alone, warmed for 12 s, middle of 90 frames, whole frame in ms; the program is 548faed535, on the 54th landing's a19f7a5ab9.

| film | sharp | shutter of 8 steps | of that `engine.clear` | bar, blurred |
|---|---|---|---|---|
| `examples/clear_tumbler` | 20.7 | 23.4 | 7.0 / 6.9 | 20 |
| the study's tumbler, everything moving | 25.1 | 45.9 | 12.8 / 20.4 | 20 |
| the study's whisky, everything moving | 33.7 | 62.3 | 14.7 / 25.4 | 35 |

**The bars for blurred frames are missed**, by a little where only the straw and the camera move, by about two times where all of it does. Thrown light is 0.5 to 2.2 of it.

A film without a clear solid pays nothing that shows: church_window 3.27 against 3.24 and blurred 23.75 against 23.63, classroom 13.95 against 13.74. Noon, church_window, street_lamps, classroom and found gave the same bytes as the landing's own program, 30 frames each, at 1 and at 8 steps.

Pipelines, with an empty cache on an L4: the largest takes 6.2 s (`clear.csFollow` with images), all 50 new ones together 55 s.

## How right it is

Against 1,024 ways a pixel, each followed to its end, in codes of 255, from `pld_render_clear_gpu_test`: a ball −0.04 on the mean and 2.3 at the worst 8 × 8, a diamond −0.03, a bubble −0.08, water in a glass −0.42 and 2.1, a dull ball +0.5 and 18 at its rim, amber +0.12 and 2.3, a stone under water +3.1 and 12.5. A ball's shadow with its bright middle is 2.6 off by 4 × 4 pixels against random rays.

## Open

1. **Vulkan only.** On a Mac the kernels that bend light aren't there: a clear solid is a thin film, what lies behind it is seen straight, and the reply says so (`CLEAR_SOLIDS_NOT_BENT`). Nobody has run the head on one yet.
2. **Time in motion.** What a step of the shutter follows anew is most of it: `clear.csFollow` runs for each of the shutter's places. `engine.shutter.lookup` is another 5 to 9 ms in the two films where all moves.
3. **Rows of different days don't compare.** `clear.csFollow` takes 4.4 ms in `clear_tumbler` here, and took 1.9 in a row of 2026-12-27 from another L4. The view's own raster, which isn't this work's, was three times faster in that row too (1.5 against 4.7), so the row says little of the program; the older program run on this L4 didn't finish within its six minutes. Three programs of 2026-12-28 are equal here.
4. **Faults:** those of the light definition, and whisky's grain.
5. **Not built, by choice:** coloured fire; gems under a shutter that turn as sharply as their facets do; lines, drawings and text seen through glass; a clear solid in a mirror; `--light all`.

## Next steps, when work goes on

1. Lines, drawings and text answer a ray, by one form that clear solids, mirrored rays and the tracer all ask (with C12-lines-3d, C12-cards and C12-film-light).
2. Time of a blurred frame, by reading a step's ways from the middle one's where they end on the same thing.
3. 128 cells a side for thrown light where a film has few solids (P3-simulation's wish).
4. What keeps its direction through thin sheets: `docs/doperpowers/ledgers/2026-12-28-c12-light-through-sheets.md` on `c12/sheets-55`.
