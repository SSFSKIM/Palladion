# AD18: what the default clock's two meanings draw in two owner plays

When two animations in one Manim play write the same object, the pinned release (Manim CE 0.20.1, printed by
every run into its output) lets the later-listed animation set the whole object on every frame, so the earlier
one's change never shows. Palladion's trunk, on its default clock, lets each animation apply the properties it
changes. This directory shows both meanings on two of the owner's own plays, from runs. Each run prints
`manim.__version__` into its output.

| play | scene, source | the two writers of one object |
|---|---|---|
| `apchem-S06-play23` (typical) | apchem-u2c03-lewis-resonance-formal-charge, `S06_ResonanceHybrid`, `scenes.py:706`, play 23 | `L.animate.shift(...)`, `R.animate.shift(...)` (they move the molecules, lone-pair dots included), then `L.dots.animate.set_opacity(0)`, `R.dots.animate.set_opacity(0)` (they change only opacity); 1.6 s, 48 frames |
| `amc10-S15-play18` (plainest) | amc10-u6c03-similar-triangles, `S15_P3_Solve`, `scenes.py:1536`, play 18 | `FadeIn(holes)`, then `pulse(holes, 1.8)` = `Indicate(holes, color=holes.get_color(), scale_factor=1.8)`; 1.0 s, 30 frames |

Each play index was checked by running the scene and counting plays: every `CairoRenderer.play` call, so
`self.play` and `self.wait` both count. Each run stops with an error unless the play at the index comes from the
named line. Both indices matched: the list of plays is at the end of each values file.

## What a viewer sees

- **S06 play 23, release:** the two molecules slide together to the centre. Their lone-pair dots stay where the
  molecules started and fade out there: in the middle frame, half-faded dots sit at the old positions while the
  letters and bonds have moved away. By the last frame they are gone.
- **S06 play 23, per property:** the dots move with their molecules and fade as they go, and are gone by the
  last frame. The first, last and after frames look the same under both meanings. Only the middle of the play
  differs.
- **S15 play 18, release:** the two "missing point" markers never appear, during the play or after it. Their
  opacity stays 0 because the Indicate copied the object after FadeIn had zeroed it. The first, middle, last and
  after frames are identical.
- **S15 play 18, per property:** the markers fade in. Halfway through they are half-opaque white discs, 1.8 times
  their size, pushed outward along the diameter. This is because the pulse scales the two-marker group about its
  own centre, and holes.get_color() is the group's own white. By the last frame they are back on the small circle
  as black dots with gold rings, and they stay visible after the play. That is the author's evident intent; the
  narration says "The two missing points" here.

## Files

- `<play>_<release|perprop>_<1-first|2-middle|3-last|4-after>.png`: the 16 frames, 480 x 270 at 30 fps.
  `release` is the scene as written, and `perprop` is the same scene with only that play replaced. Both come
  from the release's Cairo renderer. The frames are the play's first frame (k = 0), its middle frame (k = N // 2),
  its last frame (k = N - 1), and the first frame the next renderer play draws: the next play's first frame for
  S06, and the following wait's frozen frame for S15. In all four runs that fourth frame is pixel-identical to
  the state drawn the moment the play returned.
- `<play>-values.txt`: the shared object's values at those four frames in both runs. It uses the 15 columns of the
  writers golden (`read()` copied from `tests/parity/generators/writers.py`): centre and box over the whole
  family; paint from the first member with points, as Manim stores it (sRGB-encoded, before Cairo clamps);
  `in_family` meaning the object is in `scene.get_mobject_family_members()`. For S06 the shared objects are
  `L.dots` and `R.dots`, and for S15 it is `holes`. The file also lists the scene's plays as counted.
- `<play>-<release|perprop>.json`: the raw run records, from which the values files are made. They hold the plays
  as counted, the saved rows, and the shared object's members at the play's start together with the play's
  parameters (`spec`), which the SDK check reads.
- `ad18_play.py`: the driver. It runs the scene through the release's `CairoRenderer.play` loop, with the clock
  advancing a frame per frame as in a real render. Before the play the raster is stubbed, since nothing there is
  saved; from the play on it is real. In `perprop` mode, `hand_s06` or `hand_s15` replaces the one play. Each is
  built from the play's own arguments: the builders' shift vectors and rates, and the `FadeIn`'s and `Indicate`'s
  rates, colour and scale factor. Each applies each animation's own changes at that animation's own rate and
  resets nothing else.
- `ad18_shadow.py`: makes a working copy of a video's `source` by `owner_set.shadow`'s rules. Scripts are copied
  and data linked, both into the run's own box, never into the repository. `run_ad18.sh` runs one scene with
  `nice -n 19` and no network.
- `ad18_values.py`: writes the values files from the JSON records.
- `ad18_sdk_check.py`, `ad18_sdk_check.out`: the SDK check (below).
- `owner-render/`, `<play>-owner-render.out`, `ad18_owner_frames.py`: a cross-check against the owner's published
  render. The same four frames were cut from the owner's own render of each scene (the reference set's
  `media/videos/scenes/1080p30/<scene>.mp4`, which the same release made) and scaled to 480 x 270. They match this
  run's `release` frames: no pixel differs by more than 64 in any channel, and the mean difference is at most 0.5
  of 255. They do not match the `perprop` middle frames (162 and 447 such pixels). So the release PNGs show what
  the owner's video actually shows.
- `population.py`, `population.out`: the population, a shape match over V10's writers record (the ordered pass's
  writers rider, `writers.jsonl`; its line count and sha256 head the .out), filtered as the writers summary is.
  There are 78 plays in 57 scenes, 45 files and 35 videos where two Transform-family items share a member and change
  different properties. In 44 of them the later-listed item changes none of the properties the earlier one changes.
  In 6 of those 44 the record shows the earlier item changing nothing on the shared member, so the two meanings agree
  there. **The meanings differ by shape in 38 plays: 27 scenes, 23 files, 17 videos; 28 plays without the repair
  copies.** The .out lists the 44 by class pair and one line per play: the video, scene, file, play, source line,
  the pair, and what the later item resets. The six plays where nothing differs are the ones whose line reads
  "earlier changes ;".
- `resume_counts.py`, `resume_counts.out`: every updater call around one play, in order, through the pinned
  release's real Scene. Each call carries its dt, its place in the play (frame, finish, the after-loop update), the
  object it ran on (the original, or which animation copy), and the chain of the release's frames with source lines.
  The cases are:
  - a single `.animate` on a parent with a child, at two and at three levels;
  - an `AnimationGroup` on parent and child;
  - a `Succession`;
  - `suspend_mobject_updating=False`;
  - a non-dt updater beside a dt updater.

  What the runs show: at an animation's finish, `resume_updating` recurses before its own `update(dt=0)`, so a
  child at depth k is called k + 1 times at dt 0. An `AnimationGroup` leaves its `Group` on the scene holding its
  members, so after the play a member that is also another member's child is updated twice per frame.

## The SDK check

`ad18_sdk_check.py` rebuilds each play with plain shapes as a Palladion SDK scene on trunk's default clock:
- S06: each molecule is a `VGroup` of a plain `Rectangle` and the `Dot`s at the recorded centres, radii and paint.
  The four writers are listed in the owner's order.
- S15: two `Circle`s at the recorded centres, radius, stroke and fill, in a `VGroup` with `z_index` 3, under
  `FadeIn` and `Indicate` with the recorded colour and scale factor.

The scene is built and evaluated with `pld-ir` (`build`, `evaluate`), and the 15 columns are read at the same four
frames. The timeline is `Sequential(Wait(1/30), play, Wait(1/30))`, so frame 1 + k is the play's frame k and frame
1 + N is the state after it. These rows are compared with the `perprop` run's rows.

**Verdict: they agree.** The largest difference over every column, frame and object is 4.4e-16. So the per-property
pictures are what trunk evaluates, not only a description of it. The check compares evaluated values, not
pixels: trunk did not render these frames.

## Commands

The Manim runs ran on palladion-cpu, one scene at a time, with `nice -n 19` and no network (`unshare -rn`). They
used the pinned venv read-only, with TinyTeX on `PATH`. `<ad18>` is the run directory there, and `<ref>` is the
reference set's copy on that machine.

```
cd <ad18>
./run_ad18.sh amc10-u6c03-similar-triangles scenes.py S15_P3_Solve 18 1536 release amc10-S15-play18
./run_ad18.sh amc10-u6c03-similar-triangles scenes.py S15_P3_Solve 18 1536 perprop amc10-S15-play18
./run_ad18.sh apchem-u2c03-lewis-resonance-formal-charge scenes.py S06_ResonanceHybrid 23 706 release apchem-S06-play23
./run_ad18.sh apchem-u2c03-lewis-resonance-formal-charge scenes.py S06_ResonanceHybrid 23 706 perprop apchem-S06-play23
python3 ad18_values.py out apchem-S06-play23 > apchem-S06-play23-values.txt   # and amc10-S15-play18
nice -n 19 <pinned venv>/bin/python -I -B ad18_owner_frames.py <the scene's owner render .mp4> out <play>
# the SDK check: in the writers checkout on palladion-cpu (head d011ab82f, which merges trunk af0949ce4),
# using its existing release build's pld-ir (no build was started)
cd <writers checkout> && nice -n 19 tools/env python3 -B <ad18>/ad18_sdk_check.py <ad18>/out <tmp> build/release/cpp/ir/pld-ir
```
