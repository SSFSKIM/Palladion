# Phase 1 `C3`: parity registration (`V10`, first milestone)

What `C3`'s parity evidence is measured on, fixed before any comparison with Palladion exists: the measurement, the twelve videos translated first, the owner set, and the composed set. Registered on 2026-12-08 and landed with the composite's section "Parity registration" (`docs/doperpowers/plans/2026-12-05-p1-c3-authoring-math-charts.md`); registration counts from that commit. A change to anything under `tests/parity/registration/` before the scripts land is a new registration with new hashes, recorded here.

Everything below is an aggregate over the set, a name the public Manim release defines, or a scene V10 composed. Scripts are on `c3/v10-parity` (pull request #86). The commit this text first named, 8b8a089c, is f945daa2 there: the branch's history was rewritten once before its first push, and the two differ in one line of the branch's plan file and in no script. What is registered is the hashes below; registration files are local, under `~/.local/share/palladion-c3/v10/registration/`, named here by count, rule and SHA-256. Three rounds of review (high, high, medium) preceded this text; what they changed is said where it matters.

## The measurement (`tests/parity/measure.py`)

- **Frame.** 1920 x 1080, 8 bits a channel, sRGB-encoded, opaque. The scene frame is 8 units high, so one pixel is 8/1080 units, and the unit point (x, y) falls at pixel (960 + 135x, 540 - 135y) from the top-left corner.
- **Quantity.** The ink of one colour over a known background, optionally inside a window given in units.
  - Coverage: a pixel's position along the line from the background to the colour, in encoded values (root `I4`); it counts only within 2.5 codes of that line, so a pixel mixing in a third colour is not this ink.
  - Plateau: the largest coverage in the window; coverage is divided by it, so a faded shape is located as an opaque one is. Below 16/255 there is no reading.
  - Edges: the left edge lies in the first column holding normalised coverage above 0.05, at the depth given by the largest normalised coverage in that column; the other three alike. Ink narrower than 3 pixels either way has no reading.
  - Box: centre x, centre y, width, height from the four edges, in units.
  - Level: the median code, in the colour's brightest channel, over the ink's interior, which is the pixels that hold ink and whose eight neighbours all hold ink. The interior is chosen by place and never by brightness, so one pixel at the right code cannot pass a shape that is wrong. Ink too thin to have an interior has no level.
- **Agreement (`A3`).** Two readings of one registered frame agree when centre x, centre y, width and height each differ by at most 8/1080 units (with an allowance of a billionth of that for rounding, so a shape moved by exactly one pixel agrees). A rate function's value is read through the coordinate it animates, under the same bound. A quantity registered with a level of 128 reads 128 +- 1.
- **Readings are compared with readings, never with a model.** A side parallel to the grid is read exactly and a round outline within a tenth of a pixel; a corner is read inside its tip, by up to half a pixel for a right angle and more for a sharper one. The reading is a continuous function of the picture, and a shape moved by a pixel reads a pixel away, so two renderers drawing one corner read it alike.
- **Checked on Manim's own frames.** The 49 composed scenes rendered by the pinned release at 1080p, each frame composed as the release composes it (the image of what it holds static at a play's start, the moving objects over it), every registered frame read and set against the box computed from the path's control points (fill, half the stroke width, butt caps, miter joins up to Cairo's limit): 1,604 frames, 4,708 readings with a pair, 18 with a reading or a box but not both (the faint first frames of a growing or created shape). In 39 scenes every reading is within 0.1 pixel of the geometry (worst 0.094). The other 10 hold pointed shapes (arrow tips, triangles, polygons, turned shapes, lines at an angle), which read inside their tips: worst 1.363 pixels, on an arrow three frames into growing from nothing, and 0.955 or less elsewhere. The three half-opacity quantities read 128. Unit tests: `tools/env python3 -m pytest -q tests/parity` (31 passed).

## The twelve

- **Count** 12 of 337. **Seed** 20261207. **Registration file** SHA-256 `bb4d09c05f3870c3b7e6bb87478033e7dcb3d6c6d54cace91cf21c5e894612c4`; it records the SHA-256 of the feature record it was drawn from, `17633c30928e88524ca0fc5527ffae9493908b63a5ff0ce5d04d92b5aaee584b` (per-video syntactic features: 337 videos, 3,857 files). Both reproduce from `tests/parity/registration/features.py` and `twelve.py` at the branch head (rerun on 2026-12-08: the same two hashes).
- **Scenes.** A scene is a class definition with a scene ancestor and a `construct`. The record holds 5,639 definitions, 4,340 distinct by body, 4,286 distinct names per video; videos keep several versions of a script. Distinct by body is equality of the class definition's syntax tree (`ast.dump`, hashed): comments, blank lines and formatting are normalised away; names, strings, numbers, decorators and statement order are not, nor is anything outside the class (a helper it calls may differ between two equal bodies). The twelve hold 451 definitions, 217 distinct by body.
- **Rule.** (a) The hard constructs, by a seeded draw: each kind listed below is taken rarest first (fewest videos holding one); while the selection holds no video of a kind, one is drawn among the videos holding it, with probability proportional to how many instances each holds (a class definition pasted into several files of a video is one instance). (b) The weight of the vocabulary, greedily: every name with a Use count in the coverage table is carried by a selection in proportion to the selection's share of that name's uses across the set, and in full once it holds twelve 337ths of them; names weigh their owner count; videos are added one at a time, each the one that raises the carried weight most, until there are twelve, ties to the seeded order. No two of the twelve share a file that defines a scene (the set holds re-renders).
- **What it gave.** 6 videos drawn for hard constructs, 6 filled by vocabulary. Vocabulary weight carried 0.9936 of 670,117; the twelve use 315 of the 538 weighted names (0.9958 of the weight). Shares of use, where twelve average videos would hold 0.036: `always_redraw` 893 of 8,106; `ValueTracker` 652 of 5,790; `.get_value` 1,562 of 14,969; `.set_value` 947 of 12,071; `.move_to` 7,624 of 58,590; `.next_to` 4,638 of 29,101; `.arrange` 2,046 of 11,809; `MathTex` 1,949 of 27,785; `FadeIn` 4,076 of 43,988; `Write` 1,118 of 17,754; `Create` 1,615 of 16,265; `Indicate` 1,035 of 13,352; `ReplacementTransform` 279 of 4,379; `.add_updater` 375 of 4,484.
- **A first draw is superseded.** A first feature record (hash `28233f06…`, the twelve `486f8fcc…`) took an updater's second parameter as its time step; the pinned release hands a step only to a parameter named `dt`. It also kept one class per name per video. Review found both before any video was opened; the draw above is from the corrected record, and 3 of its videos were also in the first.
- **The hard kinds** (videos holding it / instances in the set; then the twelve's videos / instances). Every kind is in at least one of the twelve.

| Kind | Set: videos | Set: instances | Twelve: videos | Twelve: instances |
|---|---|---|---|---|
| own subclass of an animation | 2 | 4 | 1 | 1 |
| time step in local arithmetic | 4 | 6 | 1 | 2 |
| time step that reads what the scene moves, and does not trace | 21 | 35 | 2 | 3 |
| time step scaled by another tracker's value | 22 | 44 | 3 | 5 |
| time step into stepped state | 23 | 43 | 2 | 6 |
| time step that reads what the scene moves, and traces | 23 | 51 | 2 | 3 |
| time step under a branch only | 25 | 83 | 2 | 6 |
| typeset class built from a tracker's value | 27 | 169 | 2 | 78 |
| time step scaled by other state | 33 | 62 | 2 | 6 |
| own mobject subclass with a method that takes a time step | 39 | 62 | 2 | 5 |
| rate function of the author's own | 40 | 116 | 2 | 18 |
| time step into stepped state, with a branch | 46 | 110 | 3 | 7 |
| time step handed to the author's own code | 48 | 210 | 3 | 13 |
| always_redraw that chooses its objects by a value | 60 | 164 | 5 | 22 |
| time step at a constant rate | 75 | 204 | 6 | 31 |
| updater that keeps state without a time step | 91 | 356 | 6 | 108 |
| own subclass of a mobject base | 112 | 220 | 4 | 15 |
| max, min or int of a tracker's value | 166 | 627 | 8 | 73 |

(Instance counts are per video, so a file shared by two videos counts twice; `AD13` holds the counts over distinct files.)

## The owner set

- **Count** 16 scenes, one per video, 8 of them in the twelve's videos. **Seed** 20261207. **Registration file** SHA-256 `a5fc89a4db3ffb69f7aab22d8369e8953197f5148a3df1f489681611e8e6d665`; it records the hashes of the feature record and of the twelve's registration above. Each scene is registered as (video, ordinal of the scene, file, class), its background, its random seed, and its frames; each frame as (ordinal of its play or wait in the scene, offset inside it), with Manim's absolute index beside it, and its quantities; each quantity as a colour, a window in units, the box of the shapes' geometry, and Manim's own reading of it.
- **Rule** (`tests/parity/registration/owner_set.py`, with `instrument.py` and `shapes.py`; fifth form).
  - Candidates: a scene on Manim's plain `Scene` whose body constructs a coordinate shape (the 28 classes of `shapes.CONSTRUCTED`) and holds a play of whole frames at 30 fps that animates a coordinate, and which is the definition its file binds to its name; one drawn uniformly per video. Order: the twelve's videos in their order, then the rest in a seeded order.
  - Judged by running the scene under the pinned release without looking at it, three times: as written; with every typeset or imported outline scaled 7% when it is built; and rasterising the chosen frames as the release composes them. A shape is a path of one of `shapes.SHAPES` (the 28 and the 7 tips an arrow adds to itself), of one solid colour, whose box is the same in the first two runs (that is "placed by coordinates", decided mechanically), and which no `Transform` is carrying through in-between shapes. A `Transform`'s in-between counts as exactly defined, and its members stay shapes, when one of its ends is an affine image of the other and the points travel straight or about one centre, or one is the other moved, turned and scaled and the points travel on arcs, turning in the frame's plane: growth, rotation and `.animate` moves and stretches are kept, a morph between outlines is not.
  - A quantity is the ink of such shapes of one colour that touch or nearly touch, wholly inside the frame, read in a window 6 pixels around them, when no other path whose colour lies along the same line from the background (sine of the angle under 0.25) reaches into the window, and when Manim's own raster of the frame, read there by the registered measurement, returns the box of their geometry within half a pixel. At most 8 a frame.
  - Frames lie in a play or wait of whole frames (one that shows exactly run_time x 30 frames), wherever it stands in the scene's first 5,400 frames: up to 24, evenly spaced over the frames at which a quantity moves and the first frame of each stretch over which the same shapes stand still. A frame inside a play of fractional run time is never registered.
  - A scene whose background changes or is not opaque is refused. Accepted with at least four frames that hold a quantity. The walk stops at sixteen accepted; the set is the first sixteen accepted in its order. A candidate that fails is counted and never repaired.
- **Comparison.** Palladion's frame for a registered (play, offset) is the solved start of that play or wait plus the offset, so the comparison does not depend on what a translation does with an earlier fractional run time; with `frame_clock="manim"` (`AD5`) the absolute index is Manim's as well. Reading against reading, by the measurement above, in the registered window with the registered background. Manim's own render is read again at the comparison: a registered quantity whose Manim reading it does not reproduce within the half pixel is dropped and counted, which is what bounds any fault left in the instrument.
- **Conditions of the runs.** Each run in an OS sandbox that denies the network and every write outside the run's own directory (the driver's files lie outside it), in its own process group ended at the time bound, sockets disabled in the interpreter before the scene's module is imported, an environment built from nothing, on a copy of the video's scripts with no dotfile and nothing named like a credential; one scene at a time, at `nice`. A scene's three runs together have 600 seconds of processor time, which judges the scene (past it the candidate has failed and is counted), and 900 seconds by the clock, which only caps how long a scene may hold the machine: a scene the clock stops while it is under the processor bound is not a result, and is set aside with the load average and run once more after the rest of the walk. Every run of a scene uses one random seed (0 unless the script sets its own) and keeps the release's scene clock. After the walk nothing under the reference set was newer than its start. The scratch (copies, caches, records, logs) is deleted; nothing was rendered to disk.
- **What the walk returned (fifth form).** 30 candidates run (the walk passed 1 video with no candidate); 16 accepted. The walk ran with the scripts at 66bee4cc. Rejected: every shape's box depends on typesetting 2; fewer than four frames hold a quantity Manim's raster confirms 3. Refused: none. Failed: an error in the scene 1; another error 4; refused by the sandbox 4. What the nine failures are, by kind, read in the logs of the second walk: 8 are the method meeting a scene's own state or guards and not a defect of the scene (a data file the scene rewrites, which the working copy links into the reference set and the sandbox denies, 4; assertions of the scene's own about its layout, which the second run's 7% scaling of typeset outlines trips, 3; the scene's own handling of the exception by which the instrument stops it after its last registered frame, 1), and 1 is inside the release's own drawing of an image in the rasterising run. None is repaired, and the method stays as it is (`C3`'s ruling, 2026-12-09): a scene that reads a file other scenes rewrite is not a function of its script alone, so its frames would register whatever state the file held on the day of the walk; taking a scene's assertion out is repairing it; and the walk reached its sixteen. So the set is drawn from scenes that keep no state file and whose assertions, if they have any, survive the scaling. That is a selection to know when the set is read. 0 of the candidates drew a path with a cap or joint style of its own and were rasterised at every frame (the release keeps one drawing state for a scene). No candidate was stopped by the clock under the processor bound, so there was no rerun for load and none is counted as not run: machine busy. That count also covers a scene that only waits and uses no processor time: the clock stops it the same way, and the instrument cannot tell the two apart. The set is the first sixteen accepted in the walk's order, whenever each was run. A second walk at the same head, run alone after the first, returned the same file (the same SHA-256) and the same counts. A walk still depends on its host's speed, so the registered file is the registration.
- **What is registered.** 265 frames (5 to 24 a scene, median 20.5) in 107 plays or waits; 9 frames lie in a scene's first play or wait and 256 later (ordinal of the play: median 14, largest 75). 1,014 quantities (1 to 8 a frame, median 3), which are 50 inks over the 16 scenes, 30 of them changing position or size between registered frames. Manim's reading against its geometry over them: median 0.037 pixel, ninth decile 0.240, largest 0.500. 16 of the 16 backgrounds are black.
- **Only confirmed quantities are registered, and why.** Of 2,002 quantities asked of Manim's raster, 1,017 read within half a pixel of the shapes' geometry (1,014 of them in accepted scenes), 402 within one pixel, 227 within three, 155 further, and 201 gave no reading. The 985 others are not evidence either way. Where there is no reading the ink is fainter than the plateau floor or under three pixels: there is nothing to compare. Where the reading differs, it is smaller than the shape in 767 of 784 cases (every edge on or inside the geometry; by 1.5 pixels or less in 517): a pointed tip read inside itself, or part of the shape under ink of another colour or not yet drawn; in the rest the frame holds what the geometry does not say (an object the release shows where it stood at the play's start, a stroke drawn with a cap another path left). Nobody looks at these frames to say which, and what covers a shape may be typeset, which `A3`'s numeric rule excludes; so there a disagreement between renderers could not be laid to a shape placed by coordinates, nor an agreement credited to one. Half a pixel is the bound under which the reading is known, mechanically, to be the shapes' own box.
- **What the instrument reads.** A frame as the pinned release composes it: the image of what the release holds static at the play's start, with the objects it treats as moving drawn over it, in the one Cairo drawing state the release keeps for a scene. So an object that another object's updater moves while the release holds it static is read where the release shows it, at its place at the play's start; its geometry says otherwise, and the quantity is not confirmed.
- **Recorded, not built** (third review round; neither occurs in the set). A scene class that a nested class of the same name, or a later class of that name without a `construct`, would shadow at module scope: 0 files define a scene's name more than once. A play without `run_time=` whose length is set by an animation given its duration by position, such as a `Wait`: 0 of 85,746 plays hold one.
- **Frames outside the rule.** Of 35,265 frames the instrument walked over the candidates, 18,155 lie in plays or waits of whole frames; the rest are in plays of fractional run time and are not registered.
- **Earlier forms of the rule.** The seed never changed, and no comparison with Palladion existed while the rule did: each form selects on what the instrument can measure in Manim's own frames, and each change after the fourth came from a review of the instrument, not from an outcome. First form (a colour worn only by coordinate shapes anywhere in the frame; a quantity must move; frames before the first play of fractional run time): 12 candidates run, 0 accepted. Second (a window around the shapes in place of the whole frame): 9 run, 0 accepted. Third (shapes that stand still count): stopped at 23 run with 3 accepted, when the design session ruled that frames register by play and offset. Fourth (by play and offset): 29 run, 16 accepted, 210 frames, 697 quantities; superseded before landing. Fifth, after three rounds of review: the candidates come from the corrected feature record (so the walk's order is another); the instrument keeps the scene's clock and frame skipping and seeds the scene; it reads the frame as the release composes it; a `Transform`'s in-between shapes are no quantity; a background that changes is refused; every stretch of stillness is sampled; a run writes only inside its own directory. Between the fourth and the fifth the accepted went from 16 of 29 candidates to 16 of 30, the registered frames from 210 to 265 and the quantities from 697 to 1,014; the two walks run different candidates, so no scene-by-scene difference is meaningful.

## Named differences a reading will meet

- **A script split into its own part of an equation** (`AD12`, the `MathTex` row). Palladion sets the joined source, so a script that begins a part stands where the unsplit string puts it. The pinned Manim puts a group marker between parts, so there the script attaches to an empty group: a superscript alone does not move; a subscript alone under a slanted letter stands to the right of ours by the letter's italic correction (0.0536 units, 7.2 pixels at 1080p, under an `f`, the worst case; none under an upright letter); and two scripts on one nucleus, each in its own part, stand one after the other in Manim and stack here. At M5 a registered quantity on such an equation that reads up to 7 pixels off is attributed to this difference and is not an unexplained miss. How often: over the files of the set, a script copied into several videos counted once per copy, 27,721 `MathTex` calls, 104 with a part that begins with a script mark (87 of them in a part after the first, which is the seam case), none with two such parts in a row; the composite's figure, 70 of 27,532, is over scripts distinct by content and counts `MathTex` and `Tex` together. What is registered: the twelve hold 2 such calls in 1 video, 0 of them the seam case; the owner set's sixteen scenes hold 10, all the seam case, in 2 scenes (73 `MathTex` calls in all), and no registered quantity is that ink: a quantity is coordinate shapes whose box does not change when typeset outlines are scaled, so those equations are among the typeset positions `A3` leaves to the eye; the composed set holds no equation.

## The composed set

49 scenes, each a scene of `tests/parity/scenes/composed_manim.py` for Manim CE 0.20.1 at 30 fps, drawn in the three primaries (white for the half-opacity scene) on black so that each quantity is one colour's ink. Registered in `tests/parity/scenes/registry.py`; Manim's geometry at every registered frame is `tests/parity/goldens/v10_composed.json` (SHA-256 `3ee6e476739abe36b58f2ed4ee10af80902e2603bf64407e7980421d1b74f653`), written by `tests/parity/generators/v10_composed.py`, which asserts each scene's frame count against the pinned release. 1,604 registered frames; 4,776 registered quantities, of which 4,726 hold a box in the golden: in the other 50 the shape is not on screen yet at that frame (the 4,708 readings with a pair and the 18 with only one of the two, above, are those 4,726). No Palladion script exists: no scene's vocabulary is on trunk, and "Waits for" names the milestones that unblock it (a rendered comparison also waits for `K9`). Two readers found no scene derived from an owner scene (the 46, then the 3).

**Run times of whole frames** (46 scenes, 1,351 frames), ordered by the owner count of each scene's heaviest row. Frame k of an n-frame play shows progress k/n.

| Scene | Use | Frames | Registered | Quantities | Rows exercised | Waits for |
|---|---|---|---|---|---|---|
| `FadeWithShiftAndScale` | 40,609 | 72 | all | red, green, blue | `FadeIn`, `FadeOut` | `V5.M1`, `V4` |
| `MoveToAndShift` | 40,530 | 15 | frame 0 | red, green, blue | `move_to`, `shift`, `set_x`, `set_y`, `Square`, `Circle`, `Rectangle` | `V3.M2`, `V4` |
| `MoveToAlignedEdge` | 40,530 | 15 | frame 0 | red, green, blue | `move_to`, `get_corner`, `Rectangle`, `Square`, `Circle` | `V3.M2`, `V4` |
| `GroupPlacement` | 30,009 | 15 | frame 0 | red, green, blue | `VGroup`, `move_to`, `next_to`, `get_center` | `V3.M2`, `V4` |
| `NextTo` | 18,410 | 15 | frame 0 | red, green, blue | `next_to` | `V3.M2`, `V4` |
| `NextToDiagonalAndPoint` | 18,410 | 15 | frame 0 | red, green, blue | `next_to` | `V3.M2`, `V4` |
| `AnimateMoveShiftScale` | 16,383 | 57 | all | red, green, blue | `animate`, `move_to`, `shift`, `scale`, `smooth`, `linear` | `V3.M3`, `V4` |
| `AnimatePlacement` | 16,383 | 66 | all | red, green, blue | `animate`, `next_to`, `stretch_to_fit_width`, `set_x`, `to_edge`, `stretch` | `V3.M3`, `V4` |
| `CreateShapes` | 14,529 | 66 | all | red, green, blue | `Create`, `Line`, `Square`, `Circle` | `V5.M2`, `V4` |
| `TrackerDrivesShapes` | 11,992 | 90 | all | red, green, blue | `ValueTracker`, `get_value`, `set_value`, `always_redraw`, `add_updater`, `Dot`, `Rectangle` | `V3.M3`, `V4` (expression parameters) |
| `IndicateShapes` | 11,912 | 36 | all | red, green, blue | `Indicate` | `V5.M1`, `V4` |
| `FollowersOfMovingShapes` | 7,571 | 81 | all | red, green, blue | `add_updater`, `next_to`, `always_redraw`, `Line`, `ValueTracker` | `V3.M3`, `V4` (expression parameters) |
| `LineDotRectangle` | 7,571 | 15 | frame 0 | red, green, blue | `Line`, `Dot`, `Rectangle` | `V4` |
| `Arrange` | 7,398 | 15 | frame 0 | red, green, blue | `arrange`, `VGroup` | `V3.M2`, `V4` |
| `ArrangeDownAligned` | 7,398 | 15 | frame 0 | red, green, blue | `arrange`, `to_corner` | `V3.M2`, `V4` |
| `LaggedGroups` | 4,059 | 126 | all | red, green, blue | `LaggedStart`, `AnimationGroup`, `animate`, `shift` | `V3.M3`, `V4` |
| `RateFunctions01` | 3,357 | 36 | all | red, green, blue | `linear`, `smooth`, `there_and_back`, `animate`, `shift` | `V3.M2` (rate functions), `V3.M3`, `V4` |
| `GrowShapes` | 2,769 | 36 | all | red, green, blue | `GrowArrow`, `GrowFromCenter`, `GrowFromEdge`, `Arrow` | `V5.M1`, `V4` |
| `ScaleAndStretch` | 2,629 | 15 | frame 0 | red, green, blue | `scale`, `stretch`, `stretch_to_fit_height` | `V3.M2`, `V4` |
| `AlignTo` | 2,569 | 15 | frame 0 | red, green, blue | `align_to` | `V3.M2`, `V4` |
| `CircleArrowDashedLine` | 2,539 | 15 | frame 0 | red, green, blue | `Circle`, `Arrow`, `DashedLine` | `V4` |
| `SurroundingAndRounded` | 2,058 | 15 | frame 0 | red, green, blue | `SurroundingRectangle`, `RoundedRectangle` | `V4` |
| `HalfOpacityOverBlack` | 1,938 | 15 | frame 0 | white at level 128, in a window, white at level 128, in a window, white at level 128, in a window | `set_opacity`, `Square`, `Circle`, `Line` | `V3.M2`, `V4` |
| `PolygonArcSquare` | 1,036 | 15 | frame 0 | red, green, blue | `Polygon`, `Arc`, `move_arc_center_to`, `Square` | `V4` |
| `FitAndRotate` | 765 | 15 | frame 0 | red, green, blue | `rotate`, `scale_to_fit_width` | `V3.M2`, `V4` |
| `ToEdgeAndCorner` | 634 | 15 | frame 0 | red, green, blue | `to_corner`, `to_edge` | `V3.M2`, `V4` |
| `ElapsedTimeUpdaters` | 391 | 60 | all | red, green, blue | `add_updater`, `increment_value`, `shift`, `rotate`, `always_redraw` | `V1` (elapsed seconds), `V5.M5` |
| `GroupsReduceDifferentPoints` | 382 | 15 | frame 0 | red, green, blue | `Group`, `VGroup`, `VMobject`, `next_to` | `V3.M2` |
| `TriangleDoubleArrowEllipse` | 267 | 15 | frame 0 | red, green, blue | `Triangle`, `DoubleArrow`, `Ellipse` | `V4` |
| `RotateAndMoveAlongPath` | 201 | 66 | all | red, green, blue | `Rotate`, `MoveAlongPath`, `Arc` | `V5.M1`, `V4` |
| `RateFunctions02` | 142 | 36 | all | red, green, blue | `ease_in_out_sine`, `rush_into`, `ease_in_quad`, `animate`, `shift` | `V3.M2` (rate functions), `V3.M3`, `V4` |
| `ArrangeInGridAndMatch` | 78 | 15 | frame 0 | red, green, blue | `arrange_in_grid`, `match_x`, `match_width` | `V3.M2`, `V4` |
| `RateFunctions03` | 50 | 36 | all | red, green, blue | `rush_from`, `ease_out_sine`, `ease_in_sine`, `animate`, `shift` | `V3.M2` (rate functions), `V3.M3`, `V4` |
| `RateFunctions04` | 18 | 36 | all | red, green, blue | `ease_out_cubic`, `there_and_back_with_pause`, `ease_out_quad`, `animate`, `shift` | `V3.M2` (rate functions), `V3.M3`, `V4` |
| `RateFunctions05` | 4 | 36 | all | red, green, blue | `ease_out_back`, `wiggle`, `smoothstep`, `animate`, `shift` | `V3.M2` (rate functions), `V3.M3`, `V4` |
| `RateFunctions06` | 2 | 36 | all | red, green, blue | `ease_in_cubic`, `ease_in_expo`, `ease_out_bounce`, `animate`, `shift` | `V3.M2` (rate functions), `V3.M3`, `V4` |
| `RateFunctions07` | 1 | 36 | all | red, green, blue | `squish_rate_func`, `lingering`, `ease_in_out_cubic`, `animate`, `shift` | `V3.M2` (rate functions), `V3.M3`, `V4` |
| `RateFunctions08` | 0 | 36 | all | red, green, blue | `smoothererstep`, `exponential_decay`, `double_smooth`, `animate`, `shift` | `V3.M2` (rate functions), `V3.M3`, `V4` |
| `RateFunctions09` | 0 | 36 | all | red, green, blue | `slow_into`, `ease_out_elastic`, `ease_out_quint`, `animate`, `shift` | `V3.M2` (rate functions), `V3.M3`, `V4` |
| `RateFunctions10` | 0 | 36 | all | red, green, blue | `ease_in_out_quad`, `running_start`, `not_quite_there`, `animate`, `shift` | `V3.M2` (rate functions), `V3.M3`, `V4` |
| `RateFunctions11` | 0 | 36 | all | red, green, blue | `ease_out_quart`, `ease_out_expo`, `ease_out_circ`, `animate`, `shift` | `V3.M2` (rate functions), `V3.M3`, `V4` |
| `RateFunctions12` | 0 | 36 | all | red, green, blue | `ease_in_quint`, `ease_in_quart`, `ease_in_out_quint`, `animate`, `shift` | `V3.M2` (rate functions), `V3.M3`, `V4` |
| `RateFunctions13` | 0 | 36 | all | red, green, blue | `ease_in_out_quart`, `ease_in_out_expo`, `ease_in_out_elastic`, `animate`, `shift` | `V3.M2` (rate functions), `V3.M3`, `V4` |
| `RateFunctions14` | 0 | 36 | all | red, green, blue | `ease_in_out_circ`, `ease_in_out_bounce`, `ease_in_out_back`, `animate`, `shift` | `V3.M2` (rate functions), `V3.M3`, `V4` |
| `RateFunctions15` | 0 | 36 | all | red, green, blue | `ease_in_elastic`, `ease_in_circ`, `ease_in_bounce`, `animate`, `shift` | `V3.M2` (rate functions), `V3.M3`, `V4` |
| `RateFunctions16` | 0 | 36 | all | red, green | `ease_in_back`, `smootherstep`, `animate`, `shift` | `V3.M2` (rate functions), `V3.M3`, `V4` |

Rate functions: 47, the 17 of `manim.utils.rate_functions.__all__` and the module's 30 `ease_` functions, three a scene (two in the last), each moving a tile 4 units in 1 second; `squish_rate_func` as `squish_rate_func(smooth, 0.2, 0.8)` and `not_quite_there` as `not_quite_there(smooth, 0.7)`.

**Manim's frame clock** (3 scenes, 253 frames): run times that are not whole frames, every frame registered by its absolute index and compared under `frame_clock="manim"` (`AD5`). The generator asserts the frames of each play and wait. What the goldens show, and a test reads back from them: a run time of 0.52 s is 16 frames for a play and for a wait while a time-step updater is attached, and 15 for a wait with none; 1.37 s is 42 frames with progress (k/30)/1.37, and the end state first shows on the next play's first frame; a member of 0.52 s in a play of 1.3 s (39 frames) reaches its end between frames 15 and 16 and holds it; across five plays and waits, a stepped value has taken k - i steps of 1/30 s on absolute frame k inside the play of index i (a zero step on the first frame of each).

| Scene | Frames | Frames of each play and wait | Quantities | Rows exercised | Waits for |
|---|---|---|---|---|---|
| `FractionalPlayAndWaits` | 96 | 16, 15, 16, 42, 7 | red, green, blue | `play`, `wait`, `run_time`, `add_updater`, `animate`, `shift` | `V3.M3` (frame_clock), `V5.M5` (zero step), `V4` |
| `ShortMemberInAPlay` | 54 | 39, 15 | red, green, blue | `play`, `run_time`, `animate`, `shift`, `stretch` | `V3.M3` (frame_clock), `V4` |
| `TimeStepAcrossPlays` | 103 | 15, 30, 16, 12, 30 | red, green, blue | `play`, `wait`, `add_updater`, `increment_value`, `always_redraw`, `ValueTracker`, `shift` | `V3.M3` (frame_clock), `V5.M5` (zero step), `V1` (elapsed seconds), `V4` |

## Reviewed and reproduced

The bounds of a scene's runs (600 seconds of processor time, 900 by the clock) and the setting aside of a scene the clock stops were written after the third review round, and neither path was taken in either registered walk (0 and 0). They were then reviewed in four passes (`reviewer-high`, astra at high), the fourth of which found nothing in the code. What the passes changed is in `tests/parity/registration/owner_set.py`, last changed at 60d71da6: a scene's processor time is the kernel's account; a stopped run is charged its live helpers too; a run refused for a spent bound leaves its log; and a scene the clock stops twice is counted as not run, never withheld. With those scripts the two records were rebuilt and the walk rerun, and the three registration files came back hash for hash with the same counts (30 run, 16 accepted, 5 rejected, 9 failed; no bound met); the composed set's golden is unchanged. So the registration above stands as landed. Recorded, not fixed: a helper process that a run reaps in the instant between the driver's last look and the stop is charged twice, which can turn a scene set aside for load into a time-bound failure only when the scene is within that helper's time of the 600-second bound (issue #2).

## The camera on an owner scene (head 2 of the camera's evidence, registered 2026-12-10)

Registered before any Palladion frame of the scene exists, on the C3 session's rulings of 2026-12-10. The evidence that V7's `camera.frame` names are done: one of the owner's moving-camera scenes, translated by the rules above, drawn on both GPU hosts and read against the pinned release by the measurement above, with agreement `A3`.

- **Scene.** `amc10-u2c08-functions-graphs`, `scenes.py`, `S14_P14Solve` (SHA-256 of the file `bc9bfe79…a1da5f`; `style.py` `5987706b…bba3e1`; `audio/durations.json` `733a1475…88dbe2`). Its camera: `frame.animate.scale(0.28).move_to(ax.c2p(0, 2.7))` over 1.6 s, a wait of 1 s, `frame.animate.scale(1 / 0.28).move_to(ORIGIN)` over 1.4 s. No updater on the frame, no followed value, no turn.
- **Manim's frames.** The pinned release renders it at 1920 x 1080 and 30 fps, the owner's final settings, from a scratch copy of the unit outside the repository: 32 calls, 1,470 frames of time (49 s). A frame is named by the author's call (its ordinal among the scene's `play` and `wait` calls, a `cue` counted as the wait it makes), its offset inside the call, and its absolute index; the timeline comes from the release's own clock (`timeline.json`, `e2e2a362…a769f`).
- **Frames registered.** 94: every frame of the zoom in (call 19, 48 frames, absolute 910 to 957) and of the zoom out (call 21, 42 frames, 988 to 1029); the first and last frames of the wait between (call 20); the last still frame before the zoom (call 18, offset 88, absolute 909), and the first frame after it (call 22, offset 0, absolute 1030).
- **Quantities.** Two, both the ink of the corner dots' orange (255, 134, 47) over black.
  - *The corner dot*, the dot at the axes' (0, 3): its box gives the camera's zoom and its centre the pan. It is read in a window 6 pixels around it on every frame where it lies wholly inside the frame, 12 pixels clear of the frame's edge and of any other orange ink. It is read in all 94.
  - *The three dots*, the box of all three corner dots, read over the whole frame on the frames where all three lie wholly inside it, 6 pixels clear of the edge: 63 frames. Read before and after the stretch, it is the check that the camera returns to where it started.
- **Left out, and why.** The diamonds, the parabola, the axes and the text are not registered. During the zoom they run off the frame, and an ink cut by the frame's edge reads the edge, not the shape, so it carries nothing about the camera. Windowing them to what stays inside would register choices made with Manim's frames in view.
- **Translation.** The scene is translated by the registered rules, and two departures are declared. `scene_checks` (`guard_fades`, `assert_scene_clear`) draws nothing and is a no-op. `cue` and `hold` become waits to the same times, taken from the unit's `audio/durations.json`, so a frame's absolute index is the same instant on both sides. If the translated scene does not build, or differs before the stretch for a reason outside the camera, the comparison is cut to the stretch: the scene's state at call 18's end is authored directly, declared as such, and the reason goes to the owning lane.
- **Registration file.** `registration.json`, SHA-256 `c09c8e7dcfdd04eabc52d8197dcc8634257ca24677b9d81df2aeb8a9a37e466a`. It holds, per registered frame, its call, offset, absolute index and the index of the release's PNG (the release writes a still wait once, so the two differ), and per quantity its colour, window and Manim's reading. It is made by `register.py` (`6148adb7…c78361a`) from the release's frames and the timeline written by `timeline.py` (`d3aa2cf0…37e7e0`). The scripts and the file are local, under `~/.local/share/palladion-c3/v10/camera/s14/`, until the comparison's head commits them unchanged.

## The owner set's census of updaters, list edits and waits (`V10`, 2026-12-11)

Counts over the owner's reference set, measured to size rulings and ports. Nothing in this section is registered for comparison with Palladion. The scripts, and the summaries they printed, are in `docs/doperpowers/ledgers/2026-12-11-p1-c3-v10-census-runs/`. Each script's head says how it is run. The records are not committed; each is named here by line count and SHA-256, so that a rerun can be compared with them.

**Conditions, common to every pass.**
- Manim CE 0.20.1 in the pinned venv (`tests/parity/README.md`).
- The reference set is read at `~/.local/share/palladion-manim-ref/` and never copied.
- `drive.py` runs each unit, one unique file of a video that defines a `construct`, in a seeded order, in the owner-set driver's sandbox, on a shadow copy of its video's scripts (`tests/parity/registration/owner_set.py`, `shadow` and `attend`, as in the owner set above).
- Budgets per unit: 300 s of processor time and 900 s by the clock for a skipped pass; 1,800 s and 3,600 s for a full loop. No unit reached either bound.
- Hosts: palladion-cpu, 8 wide, in `~/c1/<checkout>/`. Small reruns on a macOS host, at most 3 wide.
- Two plays are used:
  - The release's skipping play: one step per play at t = run_time, the renderer's clock advanced by each play's exact run time.
  - The full loop: every frame at 30 fps through `Scene.play_internal` and `update_to_time`, with only the raster stubbed, and the clock advanced by whole frames.
- Every figure below names the play it was taken under.

**Equivalence of the committed scripts.** Each script was cut to the path-free form committed here and rerun on a few units. Its output equals what the version that made the records gave (`equivalence.out`):
- `instrument.py` (full loop), `lists.py` (skipping) and `waits.py` each match their records on 3 units, line for line. `lists.py` also matches on the narrow scene `S03_Solvability`, with its aligned and hit lines.
- `track.py` matches on 1 pick.
- Of the summarisers, all but `summ2.py` print byte-identical output. `summ2.py` lost its superseded Transform-subject section; `morph.py` replaces it.

### The census of live updaters on copies (full loop)

- **Records.**
  - First pass: `merged1.jsonl`, 46,556 lines, `fcc9cd05ad8f7c0f27171a8a854ad6626cd3e1c6bf4fbac3b776829f4e24a579`. That is the full loop on palladion-cpu, with its 72 scenes in 13 files replaced by `mac72.jsonl`, 949 lines, `b18b0dcc13a929530cb39b0226005375e9a21974486d4509fd1ec3a5d869250c` (`pick-mac.json`). On Linux, a font-cache miss there trips the owner's frame check, which ends the process (`os._exit`), so those scenes were run on macOS.
  - Narrowed rerun: `run2.jsonl`, 44,788 lines, `a4da81775e8a8ae8122cc96c86a9db54da4378d98524633982d0f28b300cd2ae`. It follows every subject of a Transform-family animation, not only its first.
- **Population.**
  - First pass: 1,021 units, every unique file that defines a `construct`, in 333 videos; 5,115 scenes; 146,156 plays. 4 files failed to import: 2 FileNotFoundError, 1 ModuleNotFoundError, 1 ValueError. 33 scenes raised: 18 ClearanceError, 12 KeyError, 2 AttributeError, 1 NotImplementedError.
  - Narrowed rerun: the 752 files that hold a live updater at some frame of the first pass, in 310 videos; 4,615 scenes (4,543 on palladion-cpu and the 72 on macOS); 131,288 plays.
  - `prefilter.py` (`pick-census.json`) bounds the census statically: 1,020 of the 1,021 files lie in a video whose scripts name a way to attach an updater.
- **Figures** (`summ2.out`): 10,897 animation leaves have a live updater on a copy, in 6,870 plays, 2,437 scenes and 640 files.
  - Follows (a copy changes at 2 or more frames, with no dt updater among the changing copies): 766 leaves in 359 scenes and 161 files.
  - Steps (the same, with a dt updater): 452 leaves in 215 scenes and 104 files.
  - Cancelled (the target changes at its first update only): 294 leaves in 187 scenes and 106 files.
  - `track.py` follows 11 leaves of these frame by frame against the frozen model (`track.jsonl`, 22 lines, `86bd8f57f56eeda97b433f161143ba7424350f87eeb11ea141d08c9ad0fd5041`).
- **Transform subjects that carry a live updater later** (narrowed rerun; `morph.out`):
  - Non-replacing `Transform` (12), `TransformFromCopy` (8) and `MoveToTarget` (3): 23 objects, none with dt.
  - 5 objects, in 3 scenes, had the updater attached before the play: ap2-u10c01 `scenes.py:480` and `:484`, ap2-u11c04 `scenes.py:1367`, `S10_ThreeBins.py:130` and `:173`. The other 18 were given it after.
  - `.animate`: 231 objects.

### Later list edits through families an alignment changed (skipping play)

- **Record.** `lists.jsonl`, 11,013 lines, `fdbf3b0e07103985ddaba25a0e8c2b13809c3ce8f3be1b6876b4f0486d43674b`. The summary is `lists_summary.out`.
- **Population.** 1,021 units and 4,983 scenes. That is the first pass's 5,115 less two groups of scenes the skipping play does not reach:
  - the 72 scenes Linux fonts stop;
  - 60 scenes in 10 files where the owner's frame checks end the process (`os._exit(1)`) under the skipping play before those scenes run.
  The same 4 files failed to import, and 163 scenes raised.
- **Play-count check.** Each scene's plays are compared with the census's full loop. 407 scenes differ and are left out, which leaves 4,576 scenes and 128,752 plays.
  - 285 differ by one play and raised in neither loop.
  - 6 differ by one play and raised: 5 under the skipping play only, 1 in both.
  - 96 raised under the skipping play only, with larger differences.
  - 20 raised in neither and differ by 2 or more plays: scenes that loop on the clock.
  - Cause: the owner's `cue` and `hold` wait until `self.renderer.time` reaches a time. The skipping play advances that clock by exact run times and the full loop by whole frames, so a cue whose target falls within a frame gains or drops a wait. All 140 videos with a differing scene read the renderer's clock; so do 322 of the 330 videos that hold a scene (the 333 less 3 whose only file fails to import: two FileNotFoundError, one ModuleNotFoundError).
  - The left-out scenes hold no hit. Leaving them out moves the denominator only.
- **Denominator.** 154,994 begins of the release's `Transform` family, counted by `isinstance`.
  - 3,100 changed a family: 1,466 whose object stays (`Transform` 546, `TransformFromCopy` 909, `.animate` 11) and 1,634 replaced (`ReplacementTransform`). Every one of them gained padding copies; in 919 a member was also pushed under a new group.
  - Unchanged: FadeIn 52,533; FadeOut 37,690; `.animate` 30,598; Indicate 13,705; Transform 3,668; ReplacementTransform 3,433; TransformFromCopy 1,116; the Grow family 8,552; nine smaller classes 599.
  - 151,894 + 3,100 = 154,994.
- **Narrow figure:** a later `Scene.replace` of a strict member of such a family. 10 edits in 3 scenes, 3 files and 3 videos, all through `TransformFromCopy`; in none did the alignment change the parent's own list.
  - linalg-u2c02-complete-solution `scenes.py:193` `S03_Solvability`: 2 edits, through `:188`.
  - linalg-u3c03-gram-schmidt `scenes.py:1108` `S09_LeastSquaresQR`: 7, through `:1098`.
  - amc10-u2c07-recursion-telescoping `scenes.py:136` `S02_FirstTerms`: 1, through `:93`.
  - Check 2: the three scenes rerun in the full loop give the same plays, begins and 11 hits (`check2.out`; `check2.jsonl`, 27 lines, `98cde8348f8b13239e5d8f1155a3c360782b5a59258bfdb9846ee9bed0e1959d`).
- **Wide figure:** every later list edit through such a family. 587 edits in 44 scenes, 32 files and 28 videos (37 scenes if each `repair/` copy is counted once).
  - By edit: `Scene.remove` 546 (in 19 scenes), `TransformMatchingTex` 21, `TransformMatchingShapes` 10, `Scene.replace` 10, `ShowSubmobjectsOneByOne` 0.
  - By the transform's class: `TransformFromCopy` 475, `Transform` 106, `.animate` 6.
  - In 224 removes, the alignment had also changed the parent's list.
  - By what the SDK has today, per scene: 40 reach the edit only through classes on trunk (39 through `TransformFromCopy`, 1 through `.animate`). 3 reach it only through a plain `Transform`, and 1 through both `Transform` and `TransformFromCopy`.
- **The 546 removes, rerun in the full loop.** `removes_summary.out`; `removes.jsonl`, 1,224 lines, `e91cc277f5e16ca635030bf3eb416946f6451ae104967232ec1893437db8c2a2`, on palladion-cpu, equal to the macOS run apart from the call serial. 19 scenes in 13 files; none raised.
  - Of a changed family's strict members:
    - 378 are held on the scene's list by the owner itself, which the release splits;
    - 77 are inside another list member that holds the owner, which it splits;
    - 70 are not in the scene at all, so the remove does nothing (all in ap2-u12c03 `scenes.py:707` `S06_Coil`);
    - 21 stand on the list in their own right, so nothing is split.
    378 + 77 + 70 + 21 = 546.
  - Removals of the owner itself, which the skipping pass did not record: 20. 14 were on the list, 4 inside a group on the list, and 2 not in the scene.
  - The 455 splits: 161 of the removed members are padding copies. They come in 24 remove calls. 12 calls remove every remaining member at once, so the holder leaves the list whole; for example apchem-u4c01 `scenes.py:1225` `S07_CompleteIonic` removes 110 in one call.
  - The other 12 calls each remove one member and put 29 members on the list in its place (counted once per call; it is the same per object). 8 of them are padding copies, in `S09_SameEvent` (apchem-u4c01 `scenes.py:1374`) and `S03_FirstPayoff` (calcab-u6c07 `scenes.py:307`), each counted twice with its `repair/` copy. None of the 29 has points of its own. The instrument did not read the points inside their families.
  - 426 removes are between plays. 29 are inside a play, in FadeOut's clean-up.

### Lone waits, and updaters off the scene's list (skipping play)

- **Record.** `waits.jsonl`, 71,598 lines, `fbd3c87eb2749e7abe7157074d45093719ad9fe3d1445d9b0d178ca879d8708b`. The summaries are `waits_summary.out` and `waits_split.out`.
- **Population.** The list pass's: 1,021 units and 4,983 scenes, with the same failures. The same 407 scenes are left out; they hold 4,172 waits and 874 off-scene cases, which are not counted.
- **Counted.** 48,809 lone waits in 4,505 scenes.
  - By the call line's text, 1,792 are a literal `.wait(<number>)` or `.wait()`, and 47,017 are computed: the owner's helpers (`cue`, `hold`, `at`, `c`, `until`, `finish`, `outro` and the like) or an expression on `renderer.time`.
  - Manim's verdict: 38,893 static and 9,916 non-static. 198 waits give `frozen_frame` themselves.
- **D**, whether the wait's two frame counts differ (`int(d * fps)` against `len(np.arange(0, d, 1 / fps))`): 44,284 waits at 30 fps (44,085 computed, 199 literal) and 47,024 at 15 fps.
  - For a computed wait, D is approximate. Its duration was taken from the skipping play's clock, which can differ from a render's by a fraction of a frame. D holds for nearly any duration that is not a whole number of frames.
- **A**, a holder of a dt updater (attached through `add_updater`) off the scene's family at the wait: 975 waits. 320 of them are non-static for another reason.
- **Static while A holds:** 655 waits in 246 scenes, 121 files and 84 videos. None gives `frozen_frame`, has another reason to update, or has a dt holder on the scene; the release makes each one static only because its holder is off the list. 12 are literal and 643 computed.
  - By the holder's phase: after it left for good 352 (124 scenes); before its first entry 225 (136 scenes); never on the scene 59 (5 scenes); left for good and never on 18 (2 scenes); before entry and left for good 1. 352 + 225 + 59 + 18 + 1 = 655.
  - With D at 30 fps: 605 waits, all computed. After it left 337, before entry 190, never on 59, the two mixes 18 and 1.
  - Limits of the split: it joins each wait's play index to its scene's dt-holder spans by count, not by object identity. Its "never on" is the remainder, which also takes a holder whose updater set changed while it was off.
- **Non-static only because of a suspended time-based updater:** 0.
- **Updaters off the scene's list** (an object off the scene's family across a play while holding an updater; its entry line is the first play at which it is in the family):
  - first entry with dt: 674 objects in 298 scenes, 138 files and 96 videos;
  - first entry without dt: 6,037 objects in 1,645 scenes;
  - return with dt: 0;
  - return without dt: 62 objects in 33 scenes;
  - leaving for good with dt: 387 objects in 164 scenes;
  - leaving for good without dt: 3,558 objects in 1,023 scenes.
  - The rows without dt are upper bounds: the instrument does not tell a counter from an absolute follower (`always_redraw`, `next_to`), whose first frame back writes Manim's value.
  - An object that holds an updater but is never on the scene is not recorded.

### `.animate` leaves that share a target (skipping play)

- **Record.** `leaves.jsonl`, 23,608 lines, `a9324ed261808405e13e48370993fa222442764934dcf05255553ff0547a24bc`, written by `leaves.py` through `drive.py`'s `leaves` mode. The summary is `leaves_summary.out`. `leaves.py` and `leaves_summary.py` are committed as they ran.
- **Population.** As in the list pass: 1,021 units in 333 videos, 4,983 scenes, 4 import failures, 163 scenes raised, 23 units exiting with status 1. The same 407 scenes are left out; they hold 1,672 plays with a `.animate` leaf. Counted: 4,576 scenes and 128,752 plays, of which 14,910 hold a `.animate` leaf.
- **The shared target.** Each `.animate` builder replaces its mobject's one `target` when it is written, and `MoveToTarget` captures it only when the builder is built. So two builders on one object, built together (in one `play` or one group constructor), hold the later one's target.
- **Figures.** Plays with two or more `.animate` leaves on one mobject: 11 plays in 10 scenes, 9 files, 8 videos.
  - 8 plays share one target object, in 7 scenes (6 counting the `repair/` copy once), 6 files and 5 videos. 7 stand at the play's top level and 1 inside a `Succession`.
  - 6 of the 8 have different builder calls, and Manim keeps only the later builder's call:
    - osc-fr `scenes.py:763` `S10_FR2_SeriesIdea` (19 objects) and `:946` `S12_FR2_Parallel` (37), set_stroke then set_fill, so the stroke change is lost;
    - ranal-u1c01-counting-infinity `scenes.py:1262` and `repair/scenes.py:1269` `S12_Payoff` (10 each), the same pattern;
    - geminival-u1c01-moles-mass-spectra `scenes.py:716` `S06_MassSpectrometer`: 32 dots, each with two `set_opacity` builders of different values inside a `Succession`;
    - amc10-u4c02-step-by-step `scenes.py:127` `S02_Journey`: one edge given set_color twice, where the later call is the scene's intent.
  - 2 have identical calls, in amc10-u5c07-whole-numbers `scenes.py:1297` `S16_SequenceSearch` (set_color twice with one colour). Identical calls lose nothing only for absolute verbs: with an incremental verb (`shift`, `scale`, `rotate`, ...) the shared target applies the step once. None of the identical pairs here uses one.
  - 3 plays hold separate targets, because each builder was built before the next was written:
    - regress-g2-w5-eval929-7r0hu2 `S05_Training.py:212`;
    - linalg-u2c05-graphs `scenes.py:285` `S03_Potentials`;
    - c2-2-proof-owner-quant-firms-d0-2dffbb86-20261109-050448-7cbd `S07_Inventory.py:124`.
  - The left-out scenes hold 6 more plays with a shared target.
- **The wider case.** Members after the first of a `Succession` or a lagged group that are `.animate` leaves, of any object: 149 plays in 91 scenes, 67 files and 47 videos; 1,315 leaves, 102 in a `Succession` and 1,213 in a lagged group. Such a member's target is a snapshot of its object when its builder was written. The pass did not record whether anything moved the object before the member began.
- **What Palladion gives** (`V3`'s runs on trunk at 77085238, the engine's values read with `pld-ir evaluate`), and `C3`'s ruling of 2026-12-11. A chain is a change read when its animation starts, not a target copy (`AD5`; `python/palladion/mobject/animate.py` lists the named differences).
  - Two chains of one play that set different properties both apply. `Parallel(a.animate.shift(RIGHT), a.animate.set_color(RED))` ends at (1, 0) and red in either order; `set_stroke(opacity=0.3)` beside `set_fill(opacity=0.5)` ends with both. So the four set_stroke then set_fill plays (osc-fr, ranal) dim the stroke, where Manim does not.
  - Chains one after the other each start from the one before. Two `set_opacity` chains go to the first value and then to the second: the geminival play ends as Manim's does, by another path.
  - Two chains that set the same property over the same frames are refused at build by the engine's `PROPERTY_CONFLICT`, identical calls included: the amc10-u4c02 play and the two amc10-u5c07 plays, as written. Manim plays the later value.
  - Ruled: the shared target is not reproduced and gets no refusal of the SDK's own. It is a named difference of `.animate`.

### `Scene.remove` by where its subject stands (skipping play)

- **Record.** `rmpass.jsonl`, 82,845 lines, `43f4313493891f66e2afe83182836c50621a84c0684aade436554ade02cb080e`, written by `removes.py` through `drive.py`'s `removes` mode, 8 wide on palladion-cpu. `rm2.jsonl`, 582 lines, `2ea42d299187ba0599517d6466ee5bf01574789604d9b678d90e35affed54ba4`, is the rerun of two scenes on a macOS host. The summary is `removes_pass_summary.out`, printed over `rmpass.jsonl` with those two scenes' lines replaced by `rm2.jsonl`'s.
- **The instrument fix.** As first run, the test of whether a member is drawn asked a `ValueTracker` for its fill opacity. That raised in two scenes, c2-2-proof-owner-quant-firms-d0-2dffbb86-20261109-050448-7cbd `S07_Inventory.py` `S07_Inventory` and amc10-u7c01-first-fifteen `scenes.py` `S15_Recap`, and cut their records short.
  - The committed `removes.py` counts only vector mobjects with points as drawn.
  - The two scenes were rerun with it on a macOS host and completed with the census's play counts (24 and 27).
  - Every other scene's record is the same under either test: the old test raised on the non-vector mobjects with points it met, and it raised only in those two scenes, so elsewhere it read vector mobjects only, which both tests treat alike.
- **Population.** As in the list pass: 1,021 units in 333 videos, 4,983 scenes, 4 import failures, 163 scenes raised, 23 units exiting with status 1. The same 407 scenes are left out; they hold 8,212 remove subjects.
- **Counted.** 4,576 scenes; 67,872 remove subjects in 54,267 calls, 12,071 between plays and 55,801 inside a play.
- **Between plays,** by where the subject stands when the call is made:
  - **An entry of the lists itself,** removed whole: 6,687 subjects in 2,906 calls; 1,303 scenes, 467 files, 256 videos.
  - **Inside a listed entry, which the release splits:** 4,294 subjects in 253 calls; 177 scenes, 109 files, 82 videos.
    - Counted once per call, the splits leave 194 entries on the lists in place of their holders, 191 of them drawn. The holders are mostly VGroup, MathTex, Tex, Matrix, Group and DashedLine.
    - Examples: linalg-u4c01-determinants `scenes.py:1427` `S13_Inverse` (227 subjects); `scenes.py:1093` `S10_TwoByTwo` (182); apchem-u4c01-evidence-equations-particulate `scenes.py:1225` `S07_CompleteIonic` (127).
  - **Off the lists, with no member of its family on them,** so there is nothing to do: 852 subjects in 167 calls; 108 scenes, 73 files, 60 videos.
  - **Off the lists while a member of its family is on them,** so the release removes nothing: 238 subjects in 174 calls; 126 scenes, 81 files, 58 videos. By class, the six the summary prints: VGroup 195, MathTex 15, Matrix 10, Lewis 8, Axes 3, Encounter 2 (233 of the 238).
    - Examples: linalg-u4c01-determinants `scenes.py:1427` `S13_Inverse` (7); apchem-u4c01-evidence-equations-particulate `scenes.py:762` `S04_Receipt` (6, and 6 in its `repair/` copy).
    - **Of those, with such a member drawn** (a vector member with points whose fill or stroke opacity is above 0): 209 subjects in 149 calls; 106 scenes, 71 files, 50 videos. The examples are the same.
  - 6,687 + 4,294 + 852 + 238 = 12,071, the between-play subjects.
- **Inside a play,** in the removers' clean-up: 49,671 listed entries; 5,142 inside a listed entry, which the release splits; 957 off the lists with no member of their family on them (a remover cleaning up an object already gone from the lists); 31 off the lists while a member is on them. 49,671 + 5,142 + 957 + 31 = 55,801.
- **What Palladion does, and `C3`'s ruling of 2026-12-11.** Neither change named here is on trunk at this writing.
  - Before the timeline: trunk's `Scene.remove` takes the subject's whole family off the drawn list. `V3`'s table head makes it take off by identity at the top level, as the release does; over the 27 recorded cases that call `self.remove` before their first play, the drawn list, the pinned release and the SDK's own copy of the release's lists then agree in all 27 (7 differ on trunk).
  - On the timeline: `V5`'s `Remove` item, as first built, takes the subject's whole family off. That differs from the release in the 238 subjects above, and on screen in the 209 with a member drawn.
  - Ruled: where the scene-list model decides at the item, `Remove` takes off only what the lists hold, the subject itself an entry or inside a listed entry, and a subject the lists do not hold takes nothing off. Past a model stop it takes the family off, a named difference for that case alone.

**Not measured.** Whether the padding copies a split puts on the list draw anything (the points inside their families). The 407 left-out scenes' list edits, waits and off-scene cases, which would need the full loop.

### Author updaters that step, through the full loop

- **Record.** `steps.jsonl`, 20,599 lines, `a3f590e71a1ab44ef0236bb58dc9a43805f3c271b64740e821b25f2790304393`, written by `steps.py` through `drive.py`'s `steps` mode under the release's full loop, 8 wide on palladion-cpu, 23:59:58Z to 02:22:04Z on 2026-12-12 (frozen 00:57:17Z to 01:30:36Z for a timed window). Three units exited with status 1 on that host and were rerun on a macOS host, where they exit 0: quantum-u1c01-why-quantum-computers-are-fast `scenes.py` and `repair/scenes.py` `S08_PeriodToPrimes`, and linalg-u6c02-engineering `scenes.py` `S06_Energy` (`steps-exit3.jsonl`, 82 lines, `5d0864e91c04e9c9e021702ed7d52791834f789820a59e9dd12f58c942eba03f`). Why they exited on palladion-cpu is not known. The summary is `steps-summary.out`, printed by `steps_summary.py` over the merged record (20,675 lines, `4655846dc2077665586fe8f633b527e9bfd84262b524ec945d0290585511bef5`), V5's `untraceable.json` (`e44bc1f7…`) and `steps-population-a.json`.
- **Population.** 960 units in 230 videos, in three groups: V5's core (559 scenes), a stratified sample (301) and a control (100). No unit was late. Two core scenes raised: c43ctl-u9c01-kinetic-theory-ideal-gas `S01_Hook` (the author's `assert_scene_clear`) and osc-fr `S08_FR1_Rank` (`KeyError: 2`).
- **A step** is an author updater whose kept state (a number, list or array it holds) changes between frames. Figures are scenes of those with a step, then files, videos and steps.
- **Core.** 557 scenes with an author updater, every one found by V5's key; 425 with a step.
  - A step reads a value something else changes while it is attached: 286 scenes, 120 files, 68 videos (347 steps). By animation 251 (292 steps), by another updater 113 (133), by the body 15 (16).
  - Its reads never change: 258 scenes (288 steps). The body edits its helper between plays: 160 (182). It makes or removes mobjects: 126 (140).
  - It reads another updater's write, changed between its calls: 113 scenes (133 steps). The writer is another untraceable step in 49 (61); a traceable updater in 55 (60). Through a held object, not a direct property: 20 (26).
  - It writes a property an animation also writes, and reads that object: 207 scenes, 90 files, 50 videos (236 steps). It was stepped on a play's copy, with state through its argument or bound self: 58 scenes, 34 files, 18 videos (63 steps).
  - Idle stepped object-frames, drawn state equal to the previous frame's while attached: 189,410 of 703,955 (26.9%); per scene median 1.9%, 69 scenes at 0% and 56 at 100%.
- **Sample.** 294 scenes with an author updater, all found by key; 87 with a step. Reads something else changes: 56 scenes, 42 files, 30 videos (62 steps). Writes what an animation writes and reads it: 43 (45). On a play's copy: 20 (21). Idle object-frames 41,629 of 240,588 (17.3%).
- **Control.** 27 scenes with an author updater, none named by V5's file; 1 with a step (apchem-u9c05-nonstandard-cells-electrolysis-faraday `S06_ThreeChanges`, a meter's lambda). Idle object-frames 0 of 666.

### The ordered pass: each scene's timeline, the zero step, and the reach of updaters (skipping play)

- **Record.** `playlist.jsonl`, 42,967 lines, `4ae08d91b80c3315fb2ec62eafe8cc82b3f3db33b9f6ec4792f1704d664b8025`, written by `playlist.py` (`ae81cf77…`) through `drive.py`'s `playlist` mode, 8 wide on palladion-cpu, 02:22:22Z to 03:02:55Z on 2026-12-12, with the dt-0 rider on. The rider's lines for 59 scenes were replaced by a rerun on a macOS host with the rider fixed (`dt0-rerun.jsonl`, `55e14277…`, by `playlist-rerun.py`, `ca514782…`); the merged record is `9fd81785…`. The summaries are `playlist-summary.out` (`playlist_summary.py`) and `dt0-summary.out` (`dt0_summary.py`).
- **Population.** 1,021 files in 333 videos, 4,982 scenes; 23 units exit with status 1, none late. The same 407 play-count scenes are left out (`playcount-diff.json`): 4,575 scenes and 128,751 plays counted, 61 of them raised. Five files fail to import, one more than in the list pass: an owner debug script (local-apcmp1-u12c03-induction-faraday `forks/work/S01_Hook/dbg.py`) edits a scene's lists at import time, before the instrument's per-scene state exists, and the instrument raises (`KeyError: 'events'`). That failure is the instrument's.
- **The parent's records are untouched by the rider.** Its twins are forked children; the ordered pass's own lines were byte-identical with the rider on and off in a pilot of 17 units, four runs.
- **The scene-list model's first stop** under V3's table at 98b361fce and cumulative rows (an upper bound per scene: a `.animate` layout call, Write's `reverse=True`, a plain Group's subjects and the frame limit are not visible here). With `self.remove` a stop: V3's table 82 scenes, 51 files, 37 videos, 9.8% of plays before the first stop; with Write and Create 874 (40.0%); then ShowPassingFlash 893, GrowArrow 1,171, GrowFromCenter 1,326, GrowFromEdge 1,392, MoveAlongPath 1,404, Rotate 1,432, GrowFromPoint 1,454 scenes, 459 files, 285 videos (54.7%); Transform on top 1,708 (60.8%). With `self.remove` modelled: 97; 1,176; 1,204; 1,586; 1,823; 1,912; 1,942; 1,990; 2,019 scenes, 561 files, 307 videos (64.0%); Transform 2,406 (72.2%).
- **The zero step.** At a play's first frame the release calls the updaters with dt 0 after interpolating to 0. Twins forked after begin run that call, one as is and one with the play's animated families put back to their values before begin; a play counts when they differ after the call outside the animated members themselves. 20,554 candidate plays (a family begin writes, and a live updater) in 2,476 scenes, 609 files, 292 videos; **25 differ, in 22 scenes, 16 files, 11 videos, all for one frame, none persisting** (Create 16 plays, FadeIn 5, Write 4). 577 candidates are blind: a family's member count changed across begin, and members begin added cannot be put back.
  - Two artifacts of the first rider were fixed before the figure: the swap left out ints (an int stroke width begin rewrites as a float was not put back; 35 Write plays differed falsely), and the undo after the call took a write equal to the swapped value for no write. Each can only add a difference, never remove one, so only the 59 scenes with a difference or a raise were rerun.
- **Reach** (an upper bound, not a measured difference): plays where a live updater can reach an animated mobject or its target, by class, with dt updaters and the others apart, and an earlier ReplacementTransform's source off the scene (251 plays with a dt updater, 32 without; wait-only plays not looked at). The table is in `dt0-summary.out`.
- **Opacity reads** (static, `opacity_scan.py` over the reference set): 22 of 12,393 resolved updater sites read opacity, in 16 files and 11 videos; 10 scenes hold one in their own class and 27 more name a helper that holds one (at most 37 of 4,983).
- `boundary_toy.py` (`boundary_toy.out`): the toy the bake amendment cites, the boundary rule for calls before a body statement.
- `boundary_ops_toy.py` (`boundary_ops_toy.out`) extends `boundary_toy.py`, for V5 head 2's removal order. Between two 0.1 s plays, the scene's body removes, clears or adds a dot's step updater. The first play is `d.animate.shift(UP)`; the second is a `wait` or a `FadeIn` of another object. Each case runs with and without a keeper object that has its own updater, so the boundary is static or not. Each case prints whether the boundary is static (the test of the release's `should_update_mobjects`, read after the operation), each play's `render` calls, and every call of the step and the keeper with the place in the loop that makes it. It shows:
  - A removal or a clear in the body takes effect at once. The step's last calls are play 0's resume and after-loop calls at dt 0. It is never called in play 1, whatever play 1 is.
  - Without the keeper, a removal or a clear makes the boundary static. A following wait then renders no frame and calls nothing; a following `FadeIn` renders its 3 frames.
  - An addition in the body makes the boundary non-static. The step's first call is the wait's entry call at dt 0, or, before a `FadeIn`, play 1's first frame call. Each play ends with one after-loop call at dt 0.
  - With the keeper, the keeper runs through both plays in every case: 3 frame calls and one after-loop call each, plus the wait's entry call. Its calls do not depend on the operation on the dot.

### The exact Succession follow-up: hand-offs read from the release's own loop

- **Record.** `succx.jsonl`, 7,374 lines, `f69cf015…`, written by the ordered pass's instrument (`playlist.py`, `ca514782…`, the same file as its rerun) with `SUCC_EXACT=1` through `drive.py`'s `playlist` mode, 8 wide on palladion-cpu, 04:34:32Z to 04:54:23Z on 2026-12-12. After each begin of a play holding a `Succession` at any depth, forked children play the release's loop at 15, 30 and 60 fps and log each member's begin and finish frames; the parent's records are untouched. The summary is `succx-summary.out` (`succx_summary.py`); the hashes are in `succx.record`.
- **Population.** The 485 units of `pick-succx.json`: the 1,442 scenes the ordered pass's record shows with a `Succession` play, less the 407 play-count scenes (`playcount-diff.json`). Every unit exits 0; no play raises. 2,079 plays hold a `Succession` at any depth, in 1,325 scenes, 442 files and 254 videos: 2,428 `Succession`s, 2,196 at depth 0 and 232 deeper.
- **The window rule.** The hand-off from member i is the first frame k whose time reaches i's end, and a member's window is its own when it starts exactly there and is `len(arange(0, r_i, T))` frames long (the last member's closes with the play's frames; a nested `Succession` is bounded by its own begin and finish). A dead end is a window not its own on a nested group with members or on a class of the provisional list (ReplacementTransform's kind: ReplacementTransform, TransformFromCopy, Clockwise/CounterclockwiseTransform, FadeTransform, FadeTransformPieces, TransformMatchingShapes, TransformMatchingTex).

| fps | plays with a dead end | scenes | files | videos | dead-end members by class |
|---|---|---|---|---|---|
| 30 | 21 | 17 | 11 | 9 | AnimationGroup 51, TransformMatchingTex 1, Circumscribe 1, LaggedStart 1 |
| 15 | 24 | 18 | 12 | 10 | AnimationGroup 54, TransformMatchingTex 1, Circumscribe 1, LaggedStart 1 |
| 60 | 21 | 17 | 11 | 9 | AnimationGroup 51, TransformMatchingTex 1, Circumscribe 1, LaggedStart 1 |

- **Every window not its own, unpruned, at 30 fps:** ShowPassingFlash 1,760, FadeOut 174, `_MethodAnimation` 156, Create 142, FadeIn 90, Wait 80, MoveAlongPath 58, AnimationGroup with members 51, GrowFromCenter 20, and one each of TransformMatchingTex (with members), Write, Circumscribe (with members) and LaggedStart (with members). At 15 and 60 fps the counts move by a few (`succx-summary.out`).
- **Other shapes.** A top-level `Succession` shorter than its play (its alpha runs past 1, unclipped, as the release does): 4 plays in 4 videos. A zero-length member: 1 play. A `Succession` whose own rate is not linear: 1 play (`ease_in_sine`); an enclosing group's rate not linear: none.

| chain of enclosing groups, outermost first | plays | scenes | files | videos |
|---|---|---|---|---|
| (none) | 2,032 | 1,301 | 433 | 250 |
| LaggedStart > Succession | 43 | 41 | 29 | 25 |
| AnimationGroup > Succession | 4 | 4 | 4 | 3 |
| Succession > Succession | 1 | 1 | 1 | 1 |
| Succession > AnimationGroup > Succession | 1 | 1 | 1 | 1 |

  The rows sum to 2,081 plays against the base of 2,079 because two plays hold two shapes: each nested play counts its outer `Succession` in the first row as well (S08_LenzDirection play 14, S07_Inventory play 2). Two or more levels deep: 1 play, with no `LaggedStart` among its enclosing groups.
- **Limit.** The lag ratios of the `AnimationGroup`s in a chain are not recorded.
- **Removers inside a `Succession`** (C3's split for the defect where a remover that is a member, not the last, is drawn whole again from its own end until the `Succession`'s clean-up; `remover_split.py`, `remover-split.out`, over this record, no new pass). The record keeps each member's class and its MRO, not its `remover` flag, so a remover is a member whose class or a base defaults to `remover=True` in the release (FadeOut, ShowPassingFlash, Uncreate, Unwrite, RemoveTextLetterByLetter, UntypeWithCursor, Broadcast, ShowPassingFlashWithThinningStrokeWidth); an author's own `remover=True` on another class or on a group is not seen. The split counts every `Succession` subclass and finds 17 plays (a remover member not the last, or the last of a `Succession` that ends before its play). One of them is not this defect (V1, from the scripts): S02_GasFilm play 7 is a top-level `Circumscribe` shorter than its play, the named short-item difference. That leaves **16 plays in 4 scenes, 4 files and 4 videos**: S07_StableName (10 plays, FadeOut as member 3 of 7), S34_GiltCrisis (4 plays, ShowPassingFlash as members 1 and 2 of 3), S08_LenzDirection play 14 (the nested shape: a `Circumscribe` whose ShowPassingFlash ends at 1.5 s, member 1 of an outer `Succession` followed by a `Wait` in a 3 s play, so it is cleaned up only at the outer group's end) and S07_Inventory play 2 (FadeOut as the last member of fifteen depth-2 `Succession`s, each under a second, in a 7.72 s play); by class FadeOut 11 plays, ShowPassingFlash 5. The plays one by one are in `remover-plays.txt`.

### The writers pass: several animations of one play on one object (skipping play)

- **Record.** `writers.jsonl`, 9,536 lines, `c9af04e4…`, written by the ordered pass's instrument (`playlist-writers.py` in the ledger's directory, `1817667c…`, run as `playlist.py`) with its `WRITERS=1` rider through `drive.py`'s `playlist` mode, 8 wide on palladion-cpu, 05:09:20Z to about 05:51Z on 2026-12-12; the summary is `writers-summary.out` (`writers_summary.py`); hashes in `writers.record`. A record-only line per play in which two or more leaves share a family member: each leaf's class, its chain of enclosing groups (class, lag, rate), its start and end on the play's clock (placed through `anims_with_timings`, mapped linearly from group time; group rates are monotone, so order, gaps and "ends before the play" survive), whether its rate moves past 1, its family size, and for a Transform-family leaf the properties its start and target differ in after the release's begin; and the sharing pairs with their shared counts.
- **Reading.** A leaf writes its own mobject's family (static); "Transform-family" is the release's `Transform` and its subclasses, fades and `.animate` included, each of which writes the whole object. Group identity is not recorded: "one Succession" or "one group" is two leaves with equal chains.
- **Population.** 1,021 files, 998 exit 0 and the same 23 exit 1 as the ordered pass; 4,514 scenes that ran without raising, the 407 play-count scenes left out.
- **Figures.** Plays where two or more leaves share a member: 227 plays, 147 scenes, 89 files, 69 videos. With a sharer that ends before the play: 127 plays (76 scenes, 37 files, 31 videos); with a sharer in a `Succession` or a lagged group: 41 (15 scenes, 14 files, 14 videos); two Transform-family sharers whose changed properties differ: 78 (57 scenes, 45 files, 35 videos; 74 both top-level), and of those the later-listed changes nothing the earlier changes in 44 (33 scenes, 28 files, 21 videos); a sharer ending before the play with a rate that moves past 1, then a sharer starting after a gap: none. By class pair: Create + FadeOut 88 plays, FadeIn + `.animate` 38, FadeOut + `.animate` 22, FadeIn + FadeOut 22, `.animate` + `.animate` 22, the rest below 17 (`writers-summary.out`).
- **`.animate` pairs on one object** (the release's shared target and whole-object write): the identical mobject in 11 plays (10 scenes, 9 files, 8 videos; 7 both top-level, 4 in one `Succession`); one builder's mobject inside the other's family in 11 more (parent listed first 9, child first 2, all both top-level); families that only overlap: none.

## The scene-list model's rows head: its census, and the tree's paint order against Manim (`V3`, 2026-12-11)

The rows head is the branch `c3/v3-model-table` (`.animate`, `Add` and `Remove` on the model's table; `Scene.remove` and `bring_to_back` before the timeline by identity). It is not on trunk at this writing: the figures are the branch's, at 807d9ee4a, and the tests named are trunk's. What it shows about trunk is the tree's side of the 17: in 13 of the 14 paint-order compiles and in 2 of the 3 presence compiles, what trunk draws today is not what the pinned Manim draws. Stage A computes the model's verdicts and does not read them, so these stand until the stage that reads the lists. Nothing here is registered for comparison with Palladion.

The census compiles every default compile of the suite a second time on the model's arm. It compared the rows head at 807d9ee4a with 8033b20a compile by compile, on palladion-cpu. 502 compiles that stopped before are now decided: 493 had stopped on `AnimationBuilder` and 9 on `Add`. None went the other way. Decided compiles went from 7,622 to 8,130: the 502, plus 6 from the head's 8 new tests, which add 16 compiles. 106 compiles changed their stop text to the next thing the model does not play or to an order stop (`stops.py`, which states its normalisation; the classes are in `stops.out`). At ebf194ade, before the `Scene.remove` change, the figures were the same 502 and the same 17 below, with 8,126 decided; no census compile moved between the two.

`pld-ir` read the 502 at each model step's frame:
- 101 do not build on either side (K9.b glyph binding).
- 384 draw the same on both sides.
- 17 compiles, in 13 tests, draw differently: 14 in paint order and 3 in presence.

Each of the 17 scenes was run in the pinned Manim 0.20.1 (`v3_new_diffs.py`, output `v3_new_diffs.out`). Manim agrees with the model in 16 and with the tree in 1. The runs are in `docs/doperpowers/ledgers/2026-12-11-p1-c3-v3-rows-census-runs/`.

**Paint order follows Manim's list in three cases, and the tree does not follow it in any of the three.** Manim's camera paints `scene.mobjects` in family order, each member at its last entry, so the list's order is the paint order. A play of something already on the scene changes nothing: `add_mobjects_from_animations` skips what is in the scene's family. The list moves in three ways:

- **(A) A play introduces a group that is new to the scene while its members are on.** Manim's `Scene.add` of the group takes the members out of their slots and appends them in the group's order. Instances:
  - `VGroup(t, r).animate` in test_owners `test_every_owner_remedy_builds_a_package[moved_after]`, `test_a_later_use_of_an_owner_manim_wrote_into_is_refused_with_the_facts[moved_after]` and `test_a_remedied_move_moves_what_manims_owner_holds` (two compiles);
  - a `LaggedStart`'s group in test_transform_fade `test_a_fade_delayed_in_a_lagged_group_is_refused_and_one_first_in_it_builds` and test_transform_kin `test_a_lagged_morph_into_a_target_faded_in_before_builds_and_a_fade_beside_it_is_refused`;
  - a `Succession`'s group in test_composition `test_a_member_a_stopped_succession_never_reaches_begins_only_at_its_end` and `test_a_stopped_succession_suspends_each_member_over_its_own_window` (two compiles);
  - an `AnimationGroup`'s group in test_timeline `test_an_animation_of_a_handle_that_draws_and_holds_nothing_records_nothing`;
  - `FadeOut(VGroup(r))` in test_owners `test_three_branches_ordered_draw_manims_picture`.

  The tree today: an introduction of a node already on screen places nothing (presence.py's "Paint order"), so the members keep their slots. The docstring gives this as Manim's `_setup_scene`, but Manim adds the group itself, which is not in the scene.
- **(B) `self.add` between plays appends what it adds, and moves it if it is already on.** Instances: test_owners `test_a_row_that_names_no_owner_manim_wrote_into_builds_to_the_same_bytes[7]` (two compiles) and `test_three_branches_ordered_draw_manims_picture`.

  The tree today: the SDK writes it as a lone `Add` of no length, an introduction that places nothing for what is already on. Only `scene.add` before the timeline "still moves what it adds again to the top".
- **(C) `Scene.replace`, the clean-up of a `ReplacementTransform`.** It puts the target in the source's slot and takes the target out of every list it searched before that slot. Instances: test_transform_kin (at the replacement's end), test_owners `test_three_branches_ordered_draw_manims_picture` (after its replacement), and the `[7]` compiles together with (B).

  The tree today: a replacement's handle takes its source's rank. A pinned-Manim run of eight shapes with no (A) or (B) before the replace separates (C) (`cases.py`, `manim_c.py`/`manim_c.out`; the SDK side read from the wire without the engine at 0c669544d, `sdk_c.py`/`sdk_c.out`). The run used: a target faded in on top or new; a source listed or inside a listed group; a target listed before or after the source; a target inside a listed group searched before or after the source's; a target that is a member of the source's own group. In seven of the shapes the tree's rule gives Manim's picture. It differs in one: a target also held in a listed group that Manim's search reaches only after the source's slot. `Scene.replace` takes the target out only of the lists it visits before it finds the source, so Manim keeps that later entry too and paints the target there. With `add(h(p, q), j(t, r))` then `ReplacementTransform(p, t)`, Manim paints q, t, r, the tree t, q, r, and the model q, t, r. The three census instances are not that shape, which is a reading of the hand runs, not a separate run:
  - In test_transform_kin the target is on the top-level list.
  - In the `[7]` compiles the source's slot is top-level.
  - In `three_branches` Manim's search takes `t` out of `j` before it reaches `p` in `h`.

  So each differs because (A) or (B) had already moved the source's slot in Manim and not in the tree.

**Naming.** Before this head none of the three was named as a difference anywhere on trunk: not in the timeline's or presence's docstrings, not on the coverage page (`2026-12-05-p1-c3-coverage.md`, `p1-c3-coverage/`), and not in the parity registration ledger. The coverage page's `layers` row says paint order is "by `z_index`, then by the order in which nodes were introduced". The head names A, B and C in `presence.py`'s "Paint order" until presence reads the lists (A and B at 50108f968, C at 187816b44 once the run above had separated it).

**Presence.** All three cases side with the model.
- test_transform_morph `test_the_target_is_read_where_it_stands_at_the_morphs_end` and test_transform_follow `test_both_named_differences_in_one_case`: Manim draws `b` from the start of the play that moves it beside the morph, because that play adds `b`, which was not on. The tree brings `b` on at the morph's end. The first test's docstring names this as a difference, which is to be decided against Manim, not kept by default.
- test_timeline `…draws_and_holds_nothing…`: the model matches Manim's list, but the object has no points, so nothing differs on screen.

**The tree is right in one case.** test_transform_matching `test_a_mapped_target_piece_moved_before_is_refused_and_one_moved_back_builds`, at frame 2. The model's own list is Manim's, `[b1, s_, tri]` (`sdk_tms3.out`), but its wire draws the SDK stand-in `t.morph`, the morph of `s_` into `b0` (`sdk_tms2.out`), above `tri` instead of in `s_`'s slot. A reviewer traced it to machinery that predates the head: the `after` map given to `_model_order` is empty for that TransformMatchingShapes, so `t.morph` has no source slot and takes the "else on top" fallback (`presence.py:613-614`). Why `after` stays empty was not pinned down.

**Read, not run.**
- In test_transform_fade's compile, Manim's `FadeTransform` puts its target copy under `o`, inside the `LaggedStart`'s group, while both sides draw `f.target.0` on top: the tree because `FadeTransform.places` (`morph/fade.py`) puts the copies at the front, as for a lone play; the model because its copy is a `Made` with no node, which takes the same fallback. At frame 0 the copy is transparent. This was read from the code; frames 1–44, while the copy fades in, were not run and the census does not read them.
- Why `_model_order`'s `after` map is empty for test_transform_matching's TransformMatchingShapes.

**`Scene.remove` before the timeline.** The same head made `Scene.remove` before the timeline take its subjects off by identity at the top level, as Manim's does (`extract_families=False`). Pruning inside an owner still goes by family. Of the 27 recorded cases that call `self.remove` before their first play:
- At the head, all 27 agree three ways: the SDK's drawn list, its `_manim` list, and the pinned Manim's `scene.mobjects` after the same calls (`remove_check.py`, `remove_manim.py`; inputs `remove_prefixes.out`, outputs `remove_head.out`, `remove_manim.out`).
- At 495fb07a1, 7 differed (`remove_base.out`). Five of them are the wires that moved, gen0204, own0010, own0160, own0734 and own0765, each now drawing what Manim's list holds. The other two, gen0064 and gen0279, are refused either way, by refusals that come later in the script.
