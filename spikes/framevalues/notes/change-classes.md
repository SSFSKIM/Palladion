# What changes per frame in the owner's Manim scenes

Question (from the critic of the "hand the renderer only what varies" redesign): on the owner's real
content, how many draws does a frame hold, and what changes per frame? Measured by running a random
sample of the owner's rendered scenes under the pinned Manim CE 0.20.1 with rasterizing replaced and
every animation's per-frame interpolation left as it is. Counts only. No name, string or identifier
from the reference set appears here; scenes are given by an opaque index into the seeded sample order.

## What was sampled

- **Population.** The reference set holds 338 entries. 331 of them have at least one rendered scene
  video whose script defines that scene class. Of the other 7: 5 have no rendered scene videos, 1 has
  videos that match no script class, and 1 has no source directory. A rendered scene is an mp4 under
  `source/**/videos/<module>/<quality>/` at the entry's best quality directory; that directory also
  gives the frame rate and resolution used. The 331 entries hold 4252 rendered scenes (median 13 per
  entry).
- **Draw.** `random.Random(20261210)` permutes the 331 eligible entry names (sorted by name first;
  `rng.sample`). For each entry, in that order, the same generator picks one of its rendered scenes
  uniformly. Item *k* is the *k*-th entry of the permutation, so any block of items is a random
  sample of entries, one scene each. Every item measured was rendered at 30 fps: 1080p30 or 720p30.
- **Items measured.** 99 scenes in two sets, from 106 items run (0–105). Every one of the 106 ran to
  completion; none failed.
  - **Set A: items 0–59 (60 scenes).** This is the earlier pass, with the same classification code.
    Its per-frame data was deleted. All that survives is its aggregate tables, written before the
    deletion: the class shares, static and paint-only numbers, driver split, point counts and
    robustness. It has no cause split, because that table did not yet exist when the tables were
    written.
  - **Set B: items 67–105 (39 scenes).** Full per-frame data survives. Every table below,
    including the cause split, is computed over these items.
  - **Items 60–66** ran without error, but their outputs were deleted together with set A's when I
    added a recorded field and planned to rerun them. The rerun was not possible. The MacBook was
    then under a one-minute load of about 200–240, and the lead stopped all further runs there.
    `palladion-cpu` was already below its 50 GB free-disk floor, so nothing ran there. The loss
    followed a code change and had nothing to do with what the scenes contain, so both sets remain
    random draws in the seeded order.
  - The sample was planned as 60 items and extended to 120. It stopped after item 105 because of
    the MacBook's load.
- **Scene types.** In set A, 58 scenes subclass `Scene` and 2 subclass `ThreeDScene`. In set B, 38
  subclass `Scene` and 1 subclasses `ThreeDScene`. No scene uses `MovingCameraScene` directly.

## How frames were instrumented

The tool is `spikes/framevalues/tools/manim_dryrun/` (`index.py` for the sample, `run_sample.py`
for the runner, `dryrun.py` for the per-frame instrument, `aggregate.py` for these tables, and
`selftest_scene.py`, a synthetic scene that exercises each class).

- The scene runs through `Scene.render()`, with the CLI's frame rate and resolution,
  `disable_caching`, and `write_to_movie=False`. `Scene.play_internal` and its time progression are
  not touched. Only the `CairoRenderer`'s rasterizing and writing are replaced: `render`,
  `update_frame`, `freeze_current_frame`, `save_static_frame_data` and `scene_finished`. Sound is a
  no-op.
- A frame is captured exactly where the renderer would have rendered one: each step of
  `play_internal`, and each of the `int(duration·fps)` identical frames of a frozen `wait`. Frames are
  not captured while the renderer skips.
- **Check against the real videos.** I compared each captured frame count with the frame count of
  the scene's rendered video (`ffprobe`).
  - Set A: 58 of 60 equal. One is off by 1 frame. For one scene, two rendered copies disagree with
    each other.
  - Set B: 36 of 39 equal. Three are off by 10, 2 and 1 frames (1024 against 1034, 1320 against
    1318, 1497 against 1498).
- **Caches.** Each scene ran on a copy of its entry with the entry's Tex and Pango SVG caches merged
  in. Strings the cache lacked were compiled with this Mac's LaTeX or rendered with Pango: 137 Tex
  compiles in set A; 89 Tex compiles and 13 Pango renders in set B. No placeholder glyphs were used
  anywhere.
- **Draw list.** This is what the scene's camera would draw: `Camera.get_mobjects_to_display` over
  `mobjects + foreground_mobjects`, which gives the family members with points, in draw order.
- **Drawn.** A VMobject is *drawn* if any of its paints is visible: fill alpha > 0, or stroke alpha
  > 0 with stroke width > 0, or the background stroke likewise. Alphas are compared in float32;
  Manim's rgba alpha already includes the opacity. A *draw* below means a drawn VMobject. Manim
  makes every glyph of a Tex or Text its own VMobject (`VMobjectFromSVGPath`), and these are 48% of
  draw-frames in set A and 63% in set B.
- **Classes.** Each draw is compared with its own last snapshot: the last frame in which it was in
  the draw list, drawn or not.
  - **new**: never seen before with points. Its geometry would be uploaded once.
  - **1 unchanged**: points equal within 1e-9 × object size, and paint equal within 1e-9.
  - **2 style only**: points equal; paint (rgba, stroke widths or sheen) differs.
  - **3 affine**: same point count, and the new points are an affine image of the old ones (max
    residual ≤ 1e-9 × size). Sub-kinds:
    - **3a translate**: a pure translation.
    - **3b similarity**: rotation and uniform scale, from a closed-form Umeyama fit.
    - **3c general affine**: a least-squares fit.
  - **4 non-affine, same count.**
  - **5 point count changed.**
- **Attribution.** Each changed draw is credited to the first of these that holds it:
  1. the leaf animation of the current `play` whose mobject family, or replacement target, holds
     it. It is labelled with the nearest Manim-defined class in the animation's MRO, `*` marking a
     script subclass, and `_MethodAnimation` is shown as `.animate`;
  2. an updater on the draw or on an ancestor: `always_redraw`, a Manim helper, or a script
     function;
  3. otherwise, *other*.

  On a play's first frame, a snapshot taken right after the previous play finished separates two
  kinds of change. A change made by the previous play's `finish`/clean-up is credited to that play.
  A change made later is credited to the current play's `begin`, to an updater, or to
  *between-plays* code.

## Results

Set A and set B are two independent random blocks of the same sample. Where both have a number,
both are shown.

### Draws per frame

| | frames | mean | median | p90 | p99 | max |
|---|---|---|---|---|---|---|
| set A, all frames | 92 313 | 130 | 98 | 210 | 1027 | 1083 |
| set B, all frames | 67 403 | 126 | 101 | 262 | 340 | 433 |
| set B, frames that differ from the previous | 40 311 | 129 | 106 | 269 | 340 | 433 |

- **Per-scene median draws.** The median scene's median is 98 in set A, with scenes ranging from
  19 to 929. In set B it is 106, ranging from 16 to 261.
- **Per-scene maximum draws.** The median scene peaks at 169 draws in set A and 173 in set B. The
  highest peaks are 1083 and 433.
- **Where the 929–1083 comes from.** It is one `ThreeDScene`: a surface's faces are
  `ThreeDVMobject`s, which make up 14% of set A's draw-frames.

### Change classes

| class | share of draw-frames (A / B) | share of all frames with ≥1 (A / B) | share of changing frames with ≥1 (A / B) |
|---|---|---|---|
| new | 0.7% / 0.6% | 13.6% / 9.5% | 20.8% / 15.8% |
| 1 unchanged | 86.7% / 87.1% | 98.0% / 97.4% | 97.4% / 96.1% |
| 2 style only | 4.2% / 3.6% | 24.5% / 26.6% | 37.4% / 44.5% |
| 3 affine (all) | 7.9% / 8.0% | 43.6% / 40.7% | 66.5% / 68.0% |
| 3a translate | 5.5% / 4.5% | 27.4% / 23.0% | 41.9% / 38.4% |
| 3b similarity | 2.1% / 3.3% | 25.4% / 27.1% | 38.8% / 45.2% |
| 3c general affine | 0.3% / 0.1% | 5.0% / 2.7% | 7.6% / 4.5% |
| 4 non-affine, same count | 0.3% / 0.5% | 13.1% / 12.7% | 20.0% / 21.2% |
| 5 point count changed | 0.2% / 0.1% | 12.6% / 7.6% | 19.3% / 12.7% |

- **New geometry.** Frames with at least one draw that needs new geometry (class 4, 5 or new) are
  31.3% / 25.4% of all frames and 47.7% / 42.5% of changing frames.
- **How many draws in such a frame.** In a frame that has class 4/5 draws, those draws are a median
  of 2.2% / 1.9% of that frame's draws (p90 10.0% / 8.2%). Class 4+5 draws per frame: median 0,
  p90 2 / 1, p99 11 / 15, max 48 / 136.

### Static and paint-only frames

| | set A | set B |
|---|---|---|
| fully static frames (float64 bit-identical; same in float32 and within tolerance, ±0.2 pt) | 34.3% | 40.2% |
| frames inside `wait`s | 45.3% | 45.2% |
| static frames outside a `wait` | 0.4% | 0.3% |
| `wait` frames that change (updaters run) | 11.2% | 5.4% |
| frames where the camera moved | 2.2% | 0.3% |
| **paint-only frames, of the frames that differ from their predecessor** | **8.0%** | **10.7%** |
| ... with every paint's visibility also unchanged | 8.0% | 10.7% |
| changing frames in which every draw is unchanged, style-only or affine, none new and none leaving | 51.7% | 56.7% |

- **Paint-only, as defined by the lead.** A paint-only frame differs from its predecessor in
  float32, but these are identical in float32: the drawn list, in order, and every drawn
  VMobject's points and stroke widths. A draw whose effective alpha reaches zero, or leaves zero,
  changes the drawn list, so the frame is not paint-only.
- **Stricter variant.** The variant in the second row also requires each paint's visibility (fill,
  stroke, background) to stay the same. It gives the same number.

### Why a changing frame is not paint-only (set B only)

Set B has 35 991 such frames: 53.4% of all frames and 89.3% of the changing frames.

Each frame gets one or more causes:

- **morph**: a class 4/5 draw driven by a Transform-family or other morph-like animation.
- **camera**: the camera's frame or angles moved.
- **regeneration**: a new or class 4/5 draw driven by an updater, `always_redraw`, a ValueTracker
  through an updater, or code outside animations.
- **trim**: a new or class 4/5 draw driven by Create/Write-style partial drawing. This cause was
  added to the requested list because trimming is a large share by itself.
- **moving transform**: a class 3 affine draw.
- **new or removed draw**: a draw joining or leaving the list that nothing above explains.
- **other**: everything else, such as a stroke-width or visibility-only change.

A frame with several causes is counted twice in the table below:

- **First cause:** credited to the first of its causes in the order of the list above.
- **Any cause:** counted under every cause it has, so this column sums to more than 100%.

| cause | first cause | any cause |
|---|---|---|
| morph | 6.9% | 6.9% |
| camera | 0.5% | 0.5% |
| regeneration | 24.7% | 25.4% |
| trim | 15.6% | 17.0% |
| moving transform | 49.0% | 76.2% |
| new or removed draw | 0.3% | 19.0% |
| other | 3.1% | 3.1% |

Per scene, set B, first cause as a share of the scene's changing frames that are not paint-only:

| idx | frames | morph | camera | regeneration | trim | moving transform | new/removed | other |
|---|---|---|---|---|---|---|---|---|
| 67 | 583 | 4.3% | 0.0% | 0.0% | 27.4% | 66.9% | 0.2% | 1.2% |
| 68 | 1289 | 0.0% | 0.0% | 16.1% | 0.0% | 83.8% | 0.1% | 0.0% |
| 69 | 440 | 53.0% | 0.0% | 0.5% | 28.0% | 14.8% | 0.0% | 3.9% |
| 70 | 1209 | 5.3% | 0.0% | 40.9% | 3.5% | 50.3% | 0.0% | 0.1% |
| 71 | 747 | 8.7% | 0.0% | 0.0% | 17.0% | 72.3% | 0.5% | 1.5% |
| 72 | 893 | 3.5% | 0.0% | 41.5% | 9.6% | 44.2% | 0.1% | 1.0% |
| 73 | 778 | 0.0% | 0.0% | 0.1% | 53.6% | 43.7% | 0.0% | 2.6% |
| 74 | 1010 | 0.9% | 0.0% | 85.6% | 0.1% | 10.4% | 0.1% | 2.9% |
| 75 | 879 | 16.2% | 0.0% | 0.0% | 24.0% | 53.5% | 0.1% | 6.3% |
| 76 | 1317 | 0.0% | 0.0% | 99.9% | 0.0% | 0.0% | 0.1% | 0.0% |
| 77 | 298 | 15.1% | 0.0% | 0.0% | 17.8% | 58.1% | 0.7% | 8.4% |
| 78 | 443 | 1.4% | 0.0% | 0.5% | 9.5% | 79.2% | 0.2% | 9.3% |
| 79 | 589 | 11.4% | 0.0% | 0.0% | 19.2% | 65.5% | 0.8% | 3.1% |
| 80 | 692 | 9.4% | 0.0% | 0.3% | 2.3% | 87.1% | 0.6% | 0.3% |
| 81 | 599 | 3.0% | 0.0% | 0.0% | 53.3% | 30.6% | 0.3% | 12.9% |
| 82 | 805 | 12.7% | 0.0% | 0.6% | 24.0% | 59.9% | 0.2% | 2.6% |
| 83 | 659 | 0.3% | 0.0% | 0.2% | 21.7% | 73.9% | 0.3% | 3.6% |
| 84 | 864 | 0.0% | 0.0% | 72.8% | 10.9% | 15.6% | 0.5% | 0.2% |
| 85 | 349 | 0.0% | 0.0% | 0.3% | 63.6% | 33.2% | 0.6% | 2.3% |
| 86 | 871 | 18.0% | 0.0% | 0.3% | 0.5% | 79.1% | 1.0% | 1.0% |
| 87 | 440 | 0.2% | 40.2% | 0.0% | 25.2% | 33.6% | 0.2% | 0.5% |
| 88 | 776 | 6.2% | 0.0% | 0.0% | 46.0% | 45.2% | 0.5% | 2.1% |
| 89 | 1254 | 9.0% | 0.0% | 5.2% | 24.2% | 59.4% | 0.3% | 1.9% |
| 90 | 1191 | 4.9% | 0.0% | 0.1% | 31.0% | 58.4% | 0.5% | 5.2% |
| 91 | 567 | 30.5% | 0.0% | 0.4% | 2.1% | 66.0% | 0.4% | 0.7% |
| 92 | 981 | 0.3% | 0.0% | 33.7% | 15.7% | 48.2% | 0.2% | 1.8% |
| 93 | 582 | 0.0% | 0.0% | 0.0% | 34.0% | 60.1% | 0.3% | 5.5% |
| 94 | 1002 | 0.0% | 0.0% | 61.5% | 15.4% | 15.5% | 0.1% | 7.6% |
| 95 | 429 | 11.7% | 0.0% | 15.4% | 14.7% | 55.7% | 0.2% | 2.3% |
| 96 | 827 | 0.6% | 0.0% | 94.8% | 0.0% | 4.6% | 0.0% | 0.0% |
| 97 | 919 | 26.6% | 0.0% | 0.1% | 21.3% | 48.9% | 0.1% | 3.0% |
| 98 | 1638 | 0.5% | 0.0% | 35.6% | 25.9% | 35.2% | 0.1% | 2.7% |
| 99 | 632 | 0.0% | 0.0% | 80.5% | 14.6% | 4.0% | 0.2% | 0.8% |
| 100 | 1074 | 1.5% | 0.0% | 0.0% | 19.9% | 76.4% | 0.7% | 1.6% |
| 101 | 870 | 0.2% | 0.0% | 50.9% | 2.2% | 46.2% | 0.3% | 0.1% |
| 102 | 5211 | 13.7% | 0.0% | 6.9% | 1.5% | 71.9% | 0.2% | 5.7% |
| 103 | 1118 | 0.0% | 0.0% | 99.8% | 0.0% | 0.0% | 0.2% | 0.0% |
| 104 | 544 | 0.4% | 0.0% | 20.2% | 55.7% | 12.3% | 0.6% | 10.8% |
| 105 | 622 | 2.9% | 0.0% | 0.2% | 30.5% | 59.6% | 0.3% | 6.4% |

### Classes 4, 5 and new, by driving animation (draw-frames; set A / set B)

The drivers are mapped to Palladion mechanisms as follows:

- **trim**: Create, Write, ShowPassingFlash, Circumscribe and similar animations that draw part of
  a path.
- **morph**: the Transform family, `.animate`, and the Grow/Fade/Flash/Indicate animations.
- **regeneration**: updaters and `always_redraw`.

| class | driver (share of the class's draw-frames, A / B) | by Palladion mechanism (A / B) |
|---|---|---|
| 4 non-affine | ReplacementTransform 36.6 / 36.3%, `always_redraw` 16.5 / 46.8%, TransformFromCopy 12.7 / 5.0%, Create 10.8 / 4.6%, Transform 9.5 / 3.1%, Write 8.2 / 2.3%, script updater 3.6 / 0.7% | morph 60.2 / 45.3%, regeneration 20.1 / 47.5%, trim 19.7 / 7.2% |
| 5 count changed | Write 81.1 / 82.6%, Create 8.7 / 8.1%, `always_redraw` 6.9 / 5.7%, TracedPath updater 1.4 / –, ReplacementTransform 0.6 / 1.9% (all at a play's first frame: Manim's point alignment) | trim 90.9 / 92.0%, regeneration 8.3 / 5.7%, morph 0.8 / 2.3% |
| new | script updater 87.6 / 88.2%, Write 3.3 / 2.5%, Create 2.1 / 1.3%, other 1.7 / 3.2%, ReplacementTransform 1.5 / 1.2% | regeneration 87.9 / 89.6%, trim 5.4 / 3.9%, morph 4.8 / 3.0%, outside animations 1.8 / 3.5% |

What these draws are, by Manim class (set B only):

- **new, driven by updaters:** 82% are glyphs (`VMobjectFromSVGPath`). These are number and text
  labels that script updaters rebuild as new objects every frame.
- **class 4, driven by updaters:** 73% are plain `VMobject` curves, the plots that `always_redraw`
  regenerates.
- **class 4 and class 5, driven by animations:** 81% and 89% are glyphs (Write, and Transform on
  Tex).

Frames grouped by the mechanisms their new and class 4/5 draws need (a frame counts under each
mechanism it has):

| mechanism | share of all frames (A / B) |
|---|---|
| regeneration | 15.9% / 13.5% |
| trim | 14.6% / 9.1% |
| morph | 2.5% / 3.7% |
| only trim or morph | 15.4% / 11.9% |

### Points per frame in the geometry-changing classes

These are Manim points: 4 per cubic Bézier segment, 3 coordinates each.

| quantity | over | mean (A / B) | median | p90 | p99 | max |
|---|---|---|---|---|---|---|
| class 4+5 points | all frames | 70 / 77 | 0 / 0 | 144 / 104 | 1200 / 2880 | 24 000 / 15 516 |
| class 4+5 points | frames with any | 310 / 417 | 124 / 112 | 664 / 856 | 2580 / 4204 | 24 000 / 15 516 |
| class 4+5+new points | frames with any | 376 / 470 | 220 / 188 | 684 / 972 | 2360 / 3504 | 33 040 / 20 328 |
| class 4 points | frames with any | 334 / 523 | 64 / 92 | 1080 / 1536 | 2580 / 4516 | 24 000 / 15 516 |
| class 5 points | frames with any | 207 / 138 | 116 / 104 | 308 / 248 | 1880 / 592 | 24 000 / 4516 |

### Robustness over scenes (the sampling unit)

The pooled share is followed by its 95% bootstrap interval, from 2000 resamples of scenes (seed 1),
then by the per-scene median and interquartile range.

| metric | set A pooled [95%] | set A per-scene median (IQR) | set B pooled [95%] | set B per-scene median (IQR) |
|---|---|---|---|---|
| fully static frames | 34.5% [29.5–39.1] | 35.4% (19.8–48.7) | 40.2% [36.4–44.1] | 41.3% (33.9–48.8) |
| frames with a class 4/5 draw | 22.5% [19.1–26.5] | 19.7% (11.8–31.1) | 18.4% [14.9–22.7] | 16.4% (11.8–23.7) |
| frames with a new draw | 13.6% [7.7–20.5] | 1.0% (0.6–4.1) | 9.5% [4.1–16.8] | 0.9% (0.6–2.8) |
| frames with regenerated geometry | 15.9% [9.4–23.2] | 0.1% (0.1–21.3) | 13.6% [7.4–21.5] | 0.3% (0.1–24.5) |
| frames whose geometry changes are all trim/morph | 15.4% [12.8–17.9] | 13.1% (7.3–24.4) | 11.9% [9.5–14.8] | 10.7% (6.2–17.4) |
| paint-only frames, of changing frames | 8.0% [6.4–9.8] | 8.7% (3.5–13.3) | 10.7% [7.1–13.9] | 7.7% (3.3–14.9) |
| draw-frames in class 4/5/new | 1.2% [0.8–1.8] | 0.8% (0.5–2.1) | 1.3% [0.7–2.4] | 0.8% (0.4–2.3) |
| draw-frames in class 3 (affine) | 7.9% [5.1–11.3] | 4.1% (1.9–8.6) | 8.0% [3.7–16.8] | 4.4% (1.7–7.3) |
| draw-frames in class 2 (style) | 4.2% [3.5–4.9] | 4.5% (3.0–5.7) | 3.6% [3.0–4.5] | 3.6% (2.6–5.1) |

Regeneration is concentrated in a few scenes. Most scenes regenerate in almost no frame, while a
minority regenerates geometry in most of their frames:
- **Set A:** 5 of 60 scenes have a new draw in 80% or more of their frames.
- **Set B:** in 6 of 39 scenes, regeneration is the first cause of more than 70% of the changing
  frames that are not paint-only (items 74, 76, 84, 96, 99 and 103).

## What could not be determined, and caveats

- **Draw counts are Manim's counts.** Every glyph is its own VMobject. If Palladion draws a text
  block or an equation as one draw, or as instanced glyphs, its per-frame draw count would be
  smaller; glyphs are 48–63% of draw-frames.
- **The affine threshold.** In set A, the fit residuals (max residual ÷ object size) fall into two
  clear groups: below 1e-11 (float rounding) and above 1e-8 (real non-affine change). In set B,
  about 10 000 changes fall between 1e-11 and 1e-6, against 46 501 class-4 draw-frames.
  - These are most likely tiny morph or regeneration steps, for example near the end of a smooth
    rate function. The instrument still counts them as non-affine.
  - If they were float noise instead, class 4 in set B would shrink by up to about a fifth. That
    would not change any conclusion here.
- **The other tolerances.** Changes in points or paint smaller than 1e-9 relative count as
  unchanged; there were 0.39 million such draw-frames in set A and 0.27 million in set B. The static
  and paint-only numbers are computed exactly in float32 and do not depend on this tolerance (the
  static share is the same either way to within 0.2 points).
- **Frame counts.** 4 of the 99 scenes differ from their videos by 1 to 10 frames. A likely cause
  is timing that came from narration audio; the instrument did not reproduce it exactly (sound
  calls are no-ops). This is negligible for the shares.
- **Attribution.** The driver split's assignment to Palladion mechanisms is a mapping I chose:
  - Grow, Fade, Flash and Indicate are counted as morph-like.
  - "Other" and "between-plays" at a play's first frame are code that runs outside animations.
  - Updaters are labelled by where their function comes from. Whether a script updater moves,
    regenerates or recolours a shape shows in its class, not in its label.
- **Not measured.**
  - Non-VMobject draws, such as images and point clouds: they are counted, but not classified.
  - The 4 entries rendered at 60 fps (none was drawn).
  - Entries whose scenes have no rendered video (7 of 338).
